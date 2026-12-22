#include <winsock2.h>
#include <ws2tcpip.h>
#include "TailnetTenant.h"
#include "Tailnet.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>

namespace tv {
namespace {
constexpr std::string_view kPortSuffix = ":7443";
constexpr std::string_view kNameCharacters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-";

struct ParsedAddress {
    std::array<uint8_t, 16> bytes{};
    std::string canonical;
};

std::optional<ParsedAddress> parseAddress(std::string_view text, int family) {
    if (text.find('\0') != std::string_view::npos) return std::nullopt;
    ParsedAddress out;
    char canonical[INET6_ADDRSTRLEN]{};
    if (inet_pton(family, std::string(text).c_str(), out.bytes.data()) != 1 ||
        !inet_ntop(family, out.bytes.data(), canonical, sizeof(canonical))) {
        return std::nullopt;
    }
    out.canonical = canonical;
    // One IPv4 address has one spelling, so forms such as 0100.64.0.1 are refused.
    if (family == AF_INET && out.canonical != text) return std::nullopt;
    return out;
}

bool isPort(std::string_view text) {
    uint16_t port = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), port);
    return error == std::errc{} && end == text.data() + text.size() && std::to_string(port) == text;
}

bool isTenantTarget(JsonVal route) {
    const std::string target = route.str("TCPForward");
    const std::string port = std::to_string(kTenantPort);
    return target == "127.0.0.1:" + port || target == "localhost:" + port;
}

bool isOwnTcpRoute(JsonVal route) {
    return route.isObject() && route.str("TerminateTLS").empty() && isTenantTarget(route);
}
} // namespace

TailnetScheme chooseTailnetScheme(std::string_view magicDnsSuffix, bool hasCertificates) {
    while (!magicDnsSuffix.empty() && magicDnsSuffix.back() == '.') magicDnsSuffix.remove_suffix(1);
    std::string suffix(magicDnsSuffix);
    for (char& c : suffix) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    // The added dot makes "ts.net" itself match, but not "evilts.net".
    const std::string dotted = "." + suffix;
    const bool isTailscaleOwned = dotted.ends_with(".ts.net") || dotted.ends_with(".beta.tailscale.net");
    return hasCertificates || suffix.empty() || isTailscaleOwned ? TailnetScheme::Https : TailnetScheme::Http;
}

const char* urlPrefix(TailnetScheme scheme) {
    return scheme == TailnetScheme::Http ? "http://" : "https://";
}

bool isTailnetAddress(std::string_view address) {
    if (const auto v4 = parseAddress(address, AF_INET)) {
        return v4->bytes[0] == 100 && (v4->bytes[1] & 0xC0) == 64;
    }
    constexpr std::array<uint8_t, 6> kPrefix{0xfd, 0x7a, 0x11, 0x5c, 0xa1, 0xe0};
    const auto v6 = parseAddress(address, AF_INET6);
    return v6 && std::equal(kPrefix.begin(), kPrefix.end(), v6->bytes.begin());
}

std::string tailnetUrlHost(const std::vector<std::string>& addresses) {
    std::string v6Host;
    for (const auto& address : addresses) {
        if (!isTailnetAddress(address)) continue;
        if (address.find(':') == std::string::npos) return address;
        if (v6Host.empty()) v6Host = "[" + address + "]";
    }
    return v6Host;
}

std::optional<TailnetEndpoint> parseTailnetUrl(std::string_view url) {
    const bool secure = url.starts_with("https://");
    if (!secure && !url.starts_with("http://")) return std::nullopt;
    std::string_view host = url.substr(secure ? 8 : 7);
    if (!host.ends_with(kPortSuffix)) return std::nullopt;
    host.remove_suffix(kPortSuffix.size());
    if (secure) {
        if (host.empty() || host.find_first_not_of(kNameCharacters) != std::string_view::npos) return std::nullopt;
    } else {
        const bool bracketed = host.size() > 2 && host.front() == '[' && host.back() == ']';
        const std::string_view address = bracketed ? host.substr(1, host.size() - 2) : host;
        if (bracketed != (address.find(':') != std::string_view::npos) || !isTailnetAddress(address)) {
            return std::nullopt;
        }
    }
    // Both forms are ASCII, so each character widens to itself.
    TailnetEndpoint out;
    out.host.assign(host.begin(), host.end());
    out.originHeader = L"Origin: " + std::wstring(url.begin(), url.end()) + L"\r\n";
    out.secure = secure;
    return out;
}

std::optional<std::string> parseProxyLine(std::string_view line) {
    const bool printable = std::all_of(line.begin(), line.end(), [](unsigned char c) { return c >= 0x20 && c < 0x7F; });
    if (!printable) return std::nullopt;
    std::array<std::string_view, 6> fields;
    for (size_t i = 0; i < fields.size(); ++i) {
        const size_t space = line.find(' ');
        const bool isLast = i + 1 == fields.size();
        if (isLast != (space == std::string_view::npos)) return std::nullopt;
        fields[i] = line.substr(0, space);
        if (!isLast) line.remove_prefix(space + 1);
    }
    if (fields[0] != "PROXY" || (fields[1] != "TCP4" && fields[1] != "TCP6")) return std::nullopt;
    const int family = fields[1] == "TCP4" ? AF_INET : AF_INET6;
    auto source = parseAddress(fields[2], family);
    if (!source || !parseAddress(fields[3], family) || !isPort(fields[4]) || !isPort(fields[5])) return std::nullopt;
    return std::move(source->canonical);
}

TenantRouteState evaluateTenantRoute(JsonVal config) {
    bool isPublic = false;
    config["AllowFunnel"].forEachObject([&](std::string_view key, JsonVal allowed) {
        if (key.ends_with(kPortSuffix) && allowed.boolean(false)) isPublic = true;
    });
    if (isPublic) return TenantRouteState::PublicFunnel;

    bool hasWebEntry = false, hasForeignWebEntry = false;
    config["Web"].forEachObject([&](std::string_view key, JsonVal entry) {
        if (!key.ends_with(kPortSuffix)) return;
        hasWebEntry = true;
        if (!isOwnServeWebEntry(entry)) hasForeignWebEntry = true;
    });
    if (hasForeignWebEntry) return TenantRouteState::Conflict;

    // Another route to this listener may lack the PROXY setting, and its clients could then invent an address.
    bool hasOtherRoute = false;
    config["TCP"].forEachObject([&](std::string_view port, JsonVal other) {
        if (port != "7443" && other.isObject() && isTenantTarget(other)) hasOtherRoute = true;
    });
    if (hasOtherRoute) return TenantRouteState::ExposedPrivatePort;

    if (!config["TCP"].contains("7443")) return TenantRouteState::Missing;
    const auto route = config["TCP"]["7443"];
    if (isOwnTcpRoute(route)) {
        return route.i64("ProxyProtocol", 0) == 1 ? TenantRouteState::Ready : TenantRouteState::ReplaceTcp;
    }
    const bool isOwnHttps = route.isObject() && route.boolean("HTTPS", false) && hasWebEntry;
    return isOwnHttps ? TenantRouteState::ReplaceHttps : TenantRouteState::Conflict;
}

const char* tenantRouteProblem(TenantRouteState state) {
    switch (state) {
        case TenantRouteState::PublicFunnel:
            return "Port 7443 has public Funnel access enabled";
        case TenantRouteState::Conflict:
            return "Tailscale port 7443 already serves a different application.";
        case TenantRouteState::ExposedPrivatePort:
            return "Another Tailscale route leads to TailRemote's private port 17582. Remove that route.";
        case TenantRouteState::Ready:
        case TenantRouteState::Missing:
        case TenantRouteState::ReplaceTcp:
        case TenantRouteState::ReplaceHttps:
            break;
    }
    return nullptr;
}

bool hasOwnTenantRoute(JsonVal config) {
    return isOwnTcpRoute(config["TCP"]["7443"]);
}

bool isUnknownProxyProtocolFlag(std::string_view output) {
    return output.find("not defined") != std::string_view::npos &&
           output.find("proxy-protocol") != std::string_view::npos;
}
} // namespace tv
