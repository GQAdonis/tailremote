// The tenant listener over real loopback sockets, with a stand-in for the Tailscale process check.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "TenantListener.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace tv;
using namespace tv::host_detail;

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
constexpr char kProxyLine[] = "PROXY TCP4 100.64.0.1 100.64.0.2 51234 17582\r\n";
constexpr char kAuthority[] = "100.64.0.2:7443";

class Client {
public:
    explicit Client(int port) : socket_(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
        const DWORD timeoutMs = 10000;
        setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
        connected_ = connect(socket_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
    }
    ~Client() { closesocket(socket_); }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    bool connected() const { return connected_; }
    bool sendText(const std::string& text) {
        return send(socket_, text.data(), static_cast<int>(text.size()), 0) == static_cast<int>(text.size());
    }
    /// Reads until the host closes the connection. `timedOut` tells a closed connection from an open, silent one.
    std::string readAll() {
        std::string out;
        char buffer[4096];
        int count = 0;
        while ((count = recv(socket_, buffer, sizeof(buffer), 0)) > 0) out.append(buffer, static_cast<size_t>(count));
        timedOut = count < 0 && WSAGetLastError() == WSAETIMEDOUT;
        return out;
    }
    bool timedOut = false;

private:
    SOCKET socket_;
    bool connected_ = false;
};

std::string request(const std::string& method, const std::string& host, const std::string& headers = {}, bool close = true) {
    return method + " /who HTTP/1.1\r\nHost: " + host + "\r\n" + headers + (close ? "Connection: close\r\n" : "") + "\r\n";
}

std::string roundTrip(int port, const std::string& bytes) {
    Client client(port);
    CHECK(client.connected());
    client.sendText(bytes);
    const std::string reply = client.readAll();
    CHECK(!client.timedOut);
    return reply;
}

bool isStatus(const std::string& reply, const char* code) { return reply.starts_with(std::string("HTTP/1.1 ") + code); }
bool answers(const std::string& reply, const char* viewer) {
    return isStatus(reply, "200") && reply.ends_with(std::string("\r\n\r\n") + viewer);
}

void setUpTenant(HostState& state) {
    state.localKey = "local-key";
    state.localHost = "127.0.0.1:17581";
    state.local = [&state](const Req& r) { return r.get_header_value("X-TailRemote-Local") == state.localKey; };
    state.net.scheme = TailnetScheme::Http;
    state.net.authority = kAuthority;
    state.net.selfIps = {"100.64.0.2"};
    TailnetPeer viewer;
    viewer.ips = {"100.64.0.1", "fd7a:115c:a1e0::1"};
    state.net.peers.push_back(viewer);
}

void registerWho(http::Server& server) {
    const auto who = [](const Req& r, Res& res) { res.set_content(peerIP(r), "text/plain"); };
    server.Get("/who", who);
    server.Post("/who", who);
}

void testViewerAddress(int port) {
    CHECK(answers(roundTrip(port, kProxyLine + request("GET", kAuthority)), "100.64.0.1"));
    CHECK(answers(roundTrip(port, "PROXY TCP6 fd7a:115c:a1e0::1 fd7a:115c:a1e0::2 1 2\r\n" + request("GET", kAuthority)),
                  "fd7a:115c:a1e0::1"));
    CHECK(answers(roundTrip(port, kProxyLine + request("GET", kAuthority, "X-Forwarded-For: 100.64.0.2\r\n")), "100.64.0.1"));
    // The address applies to every request on the connection.
    const std::string both = roundTrip(port, kProxyLine + request("GET", kAuthority, {}, false) + request("GET", kAuthority));
    CHECK(both.find("100.64.0.1") != both.rfind("100.64.0.1") && answers(both, "100.64.0.1"));
}

void testBadProxyLines(int port) {
    for (const std::string& line : {std::string(), std::string("PROXY UNKNOWN\r\n"),
                                    std::string("PROXY TCP4 203.0.113.7 100.64.0.2 51234 17582\r\n"),
                                    std::string("PROXY TCP4 127.0.0.1 100.64.0.2 51234 17582\r\n"),
                                    std::string("PROXY TCP4 100.64.0.1 100.64.0.2 51234 17582\n"),
                                    std::string(200, 'P') + "\r\n"}) {
        CHECK(roundTrip(port, line + request("GET", kAuthority)).empty());
    }
}

void testAccess(int port, HostState& state) {
    CHECK(isStatus(roundTrip(port, "PROXY TCP4 100.64.0.9 100.64.0.2 1 2\r\n" + request("GET", kAuthority)), "403"));
    for (const char* host : {"100.64.0.3:7443", "100.64.0.2", "pc.test.example.com:7443", "127.0.0.1:17581"}) {
        CHECK(isStatus(roundTrip(port, kProxyLine + request("GET", host, "X-TailRemote-Local: local-key\r\n")), "403"));
    }
    CHECK(isStatus(roundTrip(port, kProxyLine + request("GET", kAuthority, "Tailscale-Funnel-Request: ?1\r\n")), "403"));

    for (const char* origin : {"", "Origin: null\r\n", "Origin: https://100.64.0.2:7443\r\n", "Origin: http://evil.example\r\n"})
        CHECK(isStatus(roundTrip(port, kProxyLine + request("POST", kAuthority, origin)), "403"));
    CHECK(answers(roundTrip(port, kProxyLine + request("POST", kAuthority, "Origin: http://100.64.0.2:7443\r\n")), "100.64.0.1"));

    const auto setNet = [&](const char* authority, TailnetScheme scheme) {
        std::lock_guard lock(state.mutex);
        state.net.authority = authority;
        state.net.scheme = scheme;
    };
    setNet("100.64.0.7:7443", TailnetScheme::Http);
    CHECK(isStatus(roundTrip(port, kProxyLine + request("GET", kAuthority)), "403"));
    setNet("", TailnetScheme::Http);
    CHECK(isStatus(roundTrip(port, kProxyLine + request("GET", kAuthority)), "403"));
    setNet(kAuthority, TailnetScheme::Https);
    CHECK(isStatus(roundTrip(port, kProxyLine + request("GET", kAuthority)), "403"));
    setNet(kAuthority, TailnetScheme::Http);
}

void testSlowProxyLine(int port) {
    Client client(port);
    const ULONGLONG started = GetTickCount64();
    const std::string line = kProxyLine;
    // Steady single bytes must not extend the overall deadline.
    for (size_t i = 0; i < line.size() && GetTickCount64() - started < 9000; ++i) {
        if (!client.sendText(line.substr(i, 1))) break;
        Sleep(200);
    }
    client.sendText(request("GET", kAuthority));
    CHECK(client.readAll().empty() && !client.timedOut);
}
} // namespace

int main() {
    HostState state;
    setUpTenant(state);
    std::atomic<bool> isTailscale{true};
    std::atomic<int> checkedPort{0};
    state.tailscaleProxyVerifier = [&](int, int serverPort) { checkedPort = serverPort; return isTailscale.load(); };

    TenantListener listener(state, registerWho);
    std::string error;
    CHECK(listener.start(error, 0) && listener.port() > 0);
    const int port = listener.port();
    CHECK(listener.start(error, 0) && listener.port() == port);

    testViewerAddress(port);
    CHECK(checkedPort == port);
    testBadProxyLines(port);
    testAccess(port, state);
    testSlowProxyLine(port);

    isTailscale = false;
    CHECK(roundTrip(port, kProxyLine + request("GET", kAuthority)).empty());
    // The real check must refuse this test program too.
    TenantListener realCheck(state, registerWho);
    state.tailscaleProxyVerifier = {};
    CHECK(realCheck.start(error, 0));
    CHECK(roundTrip(realCheck.port(), kProxyLine + request("GET", kAuthority)).empty());

    TenantListener second(state, registerWho);
    CHECK(!second.start(error, port) && error.find(std::to_string(port)) != std::string::npos);
    listener.stop();
    CHECK(listener.port() == 0 && !Client(port).connected());
    CHECK(second.start(error, port));

    std::printf("test_tenant_listener: %d checks passed\n", g_checks);
    return 0;
}
