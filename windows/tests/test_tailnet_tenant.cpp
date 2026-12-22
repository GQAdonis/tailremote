// Rules for tailnets without certificates: addresses, routes and what is asked of Tailscale.
#include "Tailnet.h"
#include "TailnetTenant.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace tv;

static int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {
constexpr char kOwnRoute[] = R"({"TCP":{"7443":{"TCPForward":"127.0.0.1:17582","ProxyProtocol":1}}})";
constexpr char kOwnRouteWithoutProxy[] = R"({"TCP":{"7443":{"TCPForward":"127.0.0.1:17582"}}})";
constexpr char kOwnHttpsRoute[] =
    R"({"TCP":{"7443":{"HTTPS":true}},"Web":{"pc.test.example.com:7443":{"Handlers":{"/":{"Proxy":"http://127.0.0.1:17581"}}}}})";
constexpr wchar_t kPublishHttps[] = L"serve --bg --https=7443 http://127.0.0.1:17581";

/// A Tailscale stand-in that remembers its Serve routes and logs the calls that change them.
struct FakeTailscale {
    std::string serve = "{}";
    std::string published = kOwnRoute;
    std::string publishError;
    std::wstring failOn;
    std::vector<std::wstring> changes;

    bool operator()(std::wstring args, std::string& out, std::string& err, TailnetErrKind* kind) {
        out.clear();
        if (args == L"serve status --json") {
            out = serve;
            return true;
        }
        changes.push_back(args);
        const bool publishes = args.starts_with(L"serve --bg");
        if (args == failOn || (publishes && !publishError.empty())) {
            out = publishError;
            return failServe(err, kind, "Tailscale command failed", TailnetErrKind::Transient);
        }
        serve = publishes ? published : "{}";
        return true;
    }
};

struct Outcome {
    bool ok = false;
    std::string error;
    TailnetErrKind kind = TailnetErrKind::None;
};

Outcome configure(FakeTailscale& tailscale, TailnetScheme scheme) {
    Tailnet net;
    net.scheme = scheme;
    net.authority = scheme == TailnetScheme::Http ? "100.64.0.2:7443" : "pc.test.example.com:7443";
    if (scheme == TailnetScheme::Https) net.certDomains = {"pc.test.example.com"};
    Outcome out;
    out.ok = configureServeWith(net, out.error, &out.kind, tailscale);
    return out;
}

TenantRouteState evaluate(const char* json) {
    auto doc = JsonDoc::parse(json);
    CHECK(doc.isObject());
    return evaluateTenantRoute(doc.root());
}

std::string status(const char* suffix, const char* certDomains, const char* ips, const char* online = "true") {
    const std::string tailnet = suffix ? std::string(R"("CurrentTailnet":{"MagicDNSSuffix":")") + suffix + "\"}," : "";
    const std::string name = suffix ? suffix : "unknown";
    return R"({"BackendState":"Running",)" + tailnet + R"("CertDomains":)" + certDomains +
           R"(,"Self":{"DNSName":"pc.)" + name + R"(.","Online":)" + online + R"(,"TailscaleIPs":)" + ips +
           R"(},"Peer":{"key":{"ID":"p1","HostName":"mini","DNSName":"mini.)" + name +
           R"(.","OS":"macOS","Online":true,"TailscaleIPs":["100.64.0.1"]}}})";
}

void testSchemeTable() {
    struct Row { const char* suffix; bool certificates; TailnetScheme expected; };
    const Row rows[] = {
        {"test.example.com", true, TailnetScheme::Https},
        {"tail12345.ts.net", true, TailnetScheme::Https},
        {"tail12345.ts.net", false, TailnetScheme::Https},
        {"Tail12345.TS.NET.", false, TailnetScheme::Https},
        {"ts.net", false, TailnetScheme::Https},
        {"user.beta.tailscale.net", false, TailnetScheme::Https},
        {"", false, TailnetScheme::Https},
        {"test.example.com", false, TailnetScheme::Http},
        {"test.example.com.", false, TailnetScheme::Http},
        {"evilts.net", false, TailnetScheme::Http},
        {"ts.net.example.com", false, TailnetScheme::Http},
    };
    for (const auto& row : rows) CHECK(chooseTailnetScheme(row.suffix, row.certificates) == row.expected);
}

void testAddresses() {
    for (const char* inside : {"100.64.0.0", "100.127.255.255", "fd7a:115c:a1e0::1", "fd7a:115c:a1e0:ffff::1"})
        CHECK(isTailnetAddress(inside));
    for (const char* outside : {"100.63.255.255", "100.128.0.0", "127.0.0.1", "192.168.1.2", "0100.64.0.1", "100.64.1",
                                "fd7a:115c:a1e1::1", "::ffff:100.64.0.1", "", "100.64.0.1 ", "pc.test.example.com"})
        CHECK(!isTailnetAddress(outside));
    CHECK(tailnetUrlHost({"fd7a:115c:a1e0::2", "100.64.0.2"}) == "100.64.0.2");
    CHECK(tailnetUrlHost({"192.168.1.2", "fd7a:115c:a1e0::2"}) == "[fd7a:115c:a1e0::2]");
    CHECK(tailnetUrlHost({"192.168.1.2"}).empty());
}

void testPeerUrls() {
    const auto named = parseTailnetUrl("https://mini.tail1.ts.net:7443");
    CHECK(named && named->secure && named->host == L"mini.tail1.ts.net");
    CHECK(named->originHeader == L"Origin: https://mini.tail1.ts.net:7443\r\n");
    const auto number = parseTailnetUrl("http://100.64.0.1:7443");
    CHECK(number && !number->secure && number->host == L"100.64.0.1");
    const auto v6 = parseTailnetUrl("http://[fd7a:115c:a1e0::1]:7443");
    CHECK(v6 && v6->host == L"[fd7a:115c:a1e0::1]");
    for (const char* refused : {"", "http://mini.tail1.ts.net:7443", "http://192.168.1.2:7443", "https://mini:443",
                                "https://:7443", "https://a/b:7443", "https://a\r\nX: y:7443",
                                "http://fd7a:115c:a1e0::1:7443", "http://[100.64.0.1]:7443", "ftp://mini:7443"})
        CHECK(!parseTailnetUrl(refused));
}

void testProxyLine() {
    CHECK(parseProxyLine("PROXY TCP4 100.64.0.1 100.64.0.2 51234 17582") == "100.64.0.1");
    CHECK(parseProxyLine("PROXY TCP6 fd7a:115c:a1e0::1 fd7a:115c:a1e0::2 51234 17582") == "fd7a:115c:a1e0::1");
    CHECK(parseProxyLine("PROXY TCP6 FD7A:115C:A1E0:0::1 fd7a:115c:a1e0::2 1 2") == "fd7a:115c:a1e0::1");
    const std::string withNul("PROXY TCP4 100.64.0.1\0 100.64.0.2 1 2", 37);
    for (const std::string& refused : std::vector<std::string>{
             "", "PROXY", "PROXY UNKNOWN", "PROXY UNKNOWN 100.64.0.1 100.64.0.2 1 2", "GET / HTTP/1.1",
             "proxy TCP4 100.64.0.1 100.64.0.2 1 2", "PROXY TCP4 fd7a:115c:a1e0::1 100.64.0.2 1 2",
             "PROXY TCP6 100.64.0.1 100.64.0.2 1 2", "PROXY TCP4 100.64.0.1 nowhere 1 2",
             "PROXY TCP4 100.64.0.1 100.64.0.2 1", "PROXY TCP4 100.64.0.1 100.64.0.2 1 2 3",
             "PROXY  TCP4 100.64.0.1 100.64.0.2 1 2", "PROXY TCP4 100.64.0.1 100.64.0.2 1 2 ",
             "PROXY TCP4 100.64.0.1 100.64.0.2 65536 2", "PROXY TCP4 100.64.0.1 100.64.0.2 01 2",
             "PROXY TCP4 100.64.0.1 100.64.0.2 -1 2", "PROXY TCP4 100.64.0.1 100.64.0.2 1 \t2", withNul})
        CHECK(!parseProxyLine(refused));
}

void testStatus() {
    auto tenant = parseTailnetStatus(status("test.example.com", "[]", R"(["100.64.0.2","fd7a:115c:a1e0::2"])"));
    CHECK(tenant.ok() && tenant.net.scheme == TailnetScheme::Http);
    CHECK(tenant.net.url() == "http://100.64.0.2:7443" && tenant.net.ip == "100.64.0.2");
    CHECK(tenant.net.peers.size() == 1 && tenant.net.peers[0].url == "http://100.64.0.1:7443");
    CHECK(tenant.net.peers[0].dns == "mini.test.example.com" && tenant.net.peers[0].name == "mini");

    auto certified = parseTailnetStatus(status("test.example.com", R"(["pc.test.example.com"])", R"(["100.64.0.2"])"));
    CHECK(certified.ok() && certified.net.url() == "https://pc.test.example.com:7443");
    CHECK(certified.net.peers[0].url == "https://mini.test.example.com:7443");

    for (const char* suffix : {"tail12345.ts.net", static_cast<const char*>(nullptr)})
        CHECK(parseTailnetStatus(status(suffix, "null", R"(["100.64.0.2"])")).net.scheme == TailnetScheme::Https);

    CHECK(parseTailnetStatus(status("test.example.com", "[]", R"(["192.168.1.2"])")).error == "Tailscale address unavailable.");
    CHECK(parseTailnetStatus(status("test.example.com", "[]", R"(["100.64.0.2"])", "false")).errKind == TailnetErrKind::Transient);
    CHECK(parseTailnetStatus("{bad").error == "Connect to Tailscale");
    CHECK(Tailnet{}.url().empty());
}

void testRoutes() {
    CHECK(evaluate("{}") == TenantRouteState::Missing);
    CHECK(evaluate(kOwnRoute) == TenantRouteState::Ready);
    CHECK(evaluate(R"({"TCP":{"7443":{"TCPForward":"localhost:17582","ProxyProtocol":1}}})") == TenantRouteState::Ready);
    CHECK(evaluate(R"({"TCP":{"443":{"HTTPS":true}}})") == TenantRouteState::Missing);
    CHECK(evaluate(kOwnRouteWithoutProxy) == TenantRouteState::ReplaceTcp);
    CHECK(evaluate(R"({"TCP":{"7443":{"TCPForward":"127.0.0.1:17582","ProxyProtocol":2}}})") == TenantRouteState::ReplaceTcp);
    CHECK(evaluate(kOwnHttpsRoute) == TenantRouteState::ReplaceHttps);
    for (const char* foreign : {
             R"({"TCP":{"7443":{"TCPForward":"127.0.0.1:9000"}}})", R"({"TCP":{"7443":{"HTTPS":true}}})",
             R"({"TCP":{"7443":null}})",
             R"({"TCP":{"7443":{"TCPForward":"127.0.0.1:17582","TerminateTLS":"pc.test.example.com"}}})",
             R"({"TCP":{"7443":{"HTTPS":true}},"Web":{"pc:7443":{"Handlers":{"/":{"Proxy":"http://127.0.0.1:9000"}}}}})"})
        CHECK(evaluate(foreign) == TenantRouteState::Conflict);
    CHECK(evaluate(R"({"AllowFunnel":{"pc.test.example.com:7443":true}})") == TenantRouteState::PublicFunnel);
    CHECK(evaluate(R"({"TCP":{"7443":{"TCPForward":"127.0.0.1:17582","ProxyProtocol":1},"9000":{"TCPForward":"localhost:17582"}}})") ==
          TenantRouteState::ExposedPrivatePort);
}

void testPublishing() {
    using Calls = std::vector<std::wstring>;
    FakeTailscale fresh;
    CHECK(configure(fresh, TailnetScheme::Http).ok && configure(fresh, TailnetScheme::Http).ok);
    CHECK(fresh.changes == Calls{kPublishTenantRoute});

    FakeTailscale fromHttps;
    fromHttps.serve = kOwnHttpsRoute;
    CHECK(configure(fromHttps, TailnetScheme::Http).ok);
    CHECK((fromHttps.changes == Calls{kRemoveHttpsRoute, kPublishTenantRoute}));

    FakeTailscale toHttps;
    toHttps.serve = kOwnRoute;
    toHttps.published = kOwnHttpsRoute;
    CHECK(configure(toHttps, TailnetScheme::Https).ok);
    CHECK((toHttps.changes == Calls{kRemoveTcpRoute, kPublishHttps}));

    FakeTailscale stuck;
    stuck.serve = kOwnHttpsRoute;
    stuck.failOn = kRemoveHttpsRoute;
    const auto failed = configure(stuck, TailnetScheme::Http);
    CHECK(!failed.ok && failed.kind == TailnetErrKind::Transient && stuck.changes.size() == 1);
    stuck.failOn.clear();
    CHECK(configure(stuck, TailnetScheme::Http).ok);

    for (const char* foreign : {R"({"TCP":{"7443":{"TCPForward":"127.0.0.1:9000"}}})",
                                R"({"AllowFunnel":{"pc:7443":true}})",
                                R"({"TCP":{"9000":{"TCPForward":"127.0.0.1:17582"}}})"}) {
        FakeTailscale taken;
        taken.serve = foreign;
        const auto refused = configure(taken, TailnetScheme::Http);
        CHECK(!refused.ok && refused.kind == TailnetErrKind::Fatal && taken.changes.empty());
        CHECK(refused.error.find("login.tailscale.com") == std::string::npos);
    }
}

void testOldTailscale() {
    FakeTailscale oldCommand;
    oldCommand.publishError = "flag provided but not defined: -proxy-protocol";
    const auto refused = configure(oldCommand, TailnetScheme::Http);
    CHECK(!refused.ok && refused.kind == TailnetErrKind::Fatal && refused.error == kUpdateTailscaleMessage);

    // The route without viewer addresses must not stay published.
    FakeTailscale oldService;
    oldService.published = kOwnRouteWithoutProxy;
    const auto dropped = configure(oldService, TailnetScheme::Http);
    CHECK(!dropped.ok && dropped.error == kUpdateTailscaleMessage);
    CHECK(oldService.changes.back() == kRemoveTcpRoute && oldService.serve == "{}");

    FakeTailscale otherFailure;
    otherFailure.publishError = "access denied";
    const auto other = configure(otherFailure, TailnetScheme::Http);
    CHECK(!other.ok && other.error == "Tailscale command failed" && other.kind == TailnetErrKind::Transient);

    FakeTailscale silent;
    silent.published = "{}";
    CHECK(configure(silent, TailnetScheme::Http).kind == TailnetErrKind::Transient);
}
} // namespace

int main() {
    testSchemeTable();
    testAddresses();
    testPeerUrls();
    testProxyLine();
    testStatus();
    testRoutes();
    testPublishing();
    testOldTailscale();
    std::printf("test_tailnet_tenant: %d checks passed\n", g_checks);
    return 0;
}
