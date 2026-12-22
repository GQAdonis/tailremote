#pragma once
#include "HostInternal.h"
#include "TailnetTenant.h"
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace tv::host_detail {
/// The HTTP listener used only on tailnets without certificates, such as Headscale tenants.
/// Tailscale forwards tailnet port 7443 here and states each viewer's address in a PROXY line.
/// Start and stop it from one thread at a time.
class TenantListener {
public:
    using RegisterRoutes = std::function<void(http::Server&)>;
    TenantListener(HostState& state, RegisterRoutes registerRoutes)
        : state_(state), registerRoutes_(std::move(registerRoutes)) {}
    ~TenantListener() { stop(); }
    TenantListener(const TenantListener&) = delete;
    TenantListener& operator=(const TenantListener&) = delete;

    /// Does nothing if the listener already runs; replaces one whose accept loop has ended. Port 0 picks any free port.
    bool start(std::string& err, int port = kTenantPort);
    void stop();
    /// The listening port, or 0 when stopped.
    int port() const { return port_; }

private:
    HostState& state_;
    RegisterRoutes registerRoutes_;
    std::unique_ptr<http::Server> server_;
    std::thread thread_;
    std::atomic_bool hasEnded_{false};
    int port_ = 0;
};
} // namespace tv::host_detail
