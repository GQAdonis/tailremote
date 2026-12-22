#pragma once
#include "Json.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Rules for tailnets without HTTPS certificates, such as a Headscale tenant. TailRemote is shared there over
// HTTP: Tailscale forwards the TCP port and states each viewer's address with the PROXY protocol.
namespace tv {
/// Loopback port of the listener that accepts only connections forwarded by Tailscale.
constexpr uint16_t kTenantPort = 17582;
constexpr wchar_t kPublishTenantRoute[] = L"serve --bg --tcp=7443 --proxy-protocol=1 tcp://127.0.0.1:17582";
constexpr wchar_t kRemoveTcpRoute[] = L"serve --tcp=7443 off";
constexpr wchar_t kRemoveHttpsRoute[] = L"serve --https=7443 off";
constexpr char kUpdateTailscaleMessage[] = "Update Tailscale to use TailRemote on this network.";

enum class TailnetScheme { Https, Http };

/// HTTP is chosen only for a named tailnet that is not Tailscale's own and offers no certificates.
/// An unknown name counts as Tailscale's own, so HTTP is never chosen by accident.
TailnetScheme chooseTailnetScheme(std::string_view magicDnsSuffix, bool hasCertificates);
const char* urlPrefix(TailnetScheme scheme);

/// Addresses Tailscale and Headscale hand out: 100.64.0.0/10 and fd7a:115c:a1e0::/48.
bool isTailnetAddress(std::string_view address);
/// The host part of a shareable URL: the IPv4 address, or the bracketed IPv6 address if there is no IPv4.
std::string tailnetUrlHost(const std::vector<std::string>& addresses);

/// How to reach another device's TailRemote, read from its URL.
struct TailnetEndpoint {
    std::wstring host;
    std::wstring originHeader;
    bool secure = true;
};
/// Accepts only https://<name>:7443 and http://<tailnet address>:7443.
std::optional<TailnetEndpoint> parseTailnetUrl(std::string_view url);

/// Longest valid PROXY protocol v1 line, including CRLF.
constexpr size_t kMaxProxyLine = 107;
/// Returns the source address of a PROXY line given without its CRLF. Anything but an exact TCP4 or TCP6 line is refused.
std::optional<std::string> parseProxyLine(std::string_view line);

enum class TenantRouteState {
    Ready,
    Missing,
    // TailRemote's own route of another kind. Tailscale cannot change it in place.
    ReplaceTcp,
    ReplaceHttps,
    PublicFunnel,
    Conflict,
    ExposedPrivatePort,
};
TenantRouteState evaluateTenantRoute(JsonVal serveConfig);
/// The message for a state that TailRemote must not change by itself, or nullptr.
const char* tenantRouteProblem(TenantRouteState state);
bool hasOwnTenantRoute(JsonVal serveConfig);
/// True when the output of a failed command says this Tailscale does not know --proxy-protocol.
bool isUnknownProxyProtocolFlag(std::string_view output);
} // namespace tv
