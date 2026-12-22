#include "TenantListener.h"

namespace tv::host_detail {
bool TenantListener::start(std::string& err, int port) {
    if (server_ && !hasEnded_) return true;
    stop();
    auto server = std::make_unique<http::Server>();
    server->require_proxy_line([this](int clientPort, int serverPort) {
        return isTailscaleProxyPeer(state_, clientPort, serverPort);
    });
    registerTenantAuth(*server, state_);
    registerRoutes_(*server);
    const int bound = port == 0 ? server->bind_to_any_port("127.0.0.1")
                                : (server->bind_to_port("127.0.0.1", port) ? port : -1);
    if (bound <= 0) {
        err = "TailRemote could not open local port " + std::to_string(port) + ".";
        return false;
    }
    server_ = std::move(server);
    port_ = bound;
    thread_ = std::thread([this, raw = server_.get()] {
        raw->listen_after_bind();
        hasEnded_ = true;
    });
    return true;
}

void TenantListener::stop() {
    if (server_) server_->stop();
    if (thread_.joinable()) thread_.join();
    server_.reset();
    hasEnded_ = false;
    port_ = 0;
}
} // namespace tv::host_detail
