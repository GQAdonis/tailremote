import Foundation

/// The HTTP listener used only on tailnets without certificates, such as Headscale tenants.
/// Tailscale forwards tailnet port 7443 here and states each viewer's address in a PROXY line.
extension HostHTTPServer {
    /// Starts the listener before its route is published. Does nothing if it is already running.
    func startTenantListener() async throws {
        if let tenantListener, await tenantListener.listeningPort != nil { return }
        await stopTenantListener()

        let newServer = TailHTTPServer(
            host: "127.0.0.1", port: tenantPort, pacer: pacer,
            proxyPolicy: ProxyProtocolPolicy(verifyPeer: tailscaleProxyVerifier)
        )
        tenantListener = newServer
        tenantTask = Task {
            do { try await newServer.run { request in await self.httpResponseTenant(to: request) } }
            catch is CancellationError { }
            catch { NSLog("TailRemote tenant HTTP: %@", error.localizedDescription) }
        }
        do {
            try await newServer.waitUntilListening()
        } catch {
            await stopTenantListener()
            throw TSAccess.AccessError(
                "TailRemote could not open local port \(tenantPort): \(error.localizedDescription)"
            )
        }
    }

    func stopTenantListener() async {
        let server = tenantListener
        let task = tenantTask
        tenantListener = nil
        tenantTask = nil
        await server?.stop()
        task?.cancel()
    }

    var tenantListeningPort: UInt16? {
        get async { await tenantListener?.listeningPort }
    }

    /// Never local: every request here comes from a tailnet device, whatever headers it sends.
    private func httpResponseTenant(to request: HTTPRequest) async -> HostResponse {
        guard request.headers["tailscale-funnel-request"] == nil,
              let viewerIP = request.proxiedClientIP,
              let host = request.headers["host"] else {
            return .error("Private connection required.", status: 403)
        }
        let origin = "http://" + host
        guard origin == remoteOrigin else {
            return .error("Unknown host.", status: 403)
        }
        guard remoteAvailable else {
            return remoteUnavailableResponse(to: request, origin: origin)
        }
        return await response(
            to: request, local: false, direct: false, origin: origin, clientIP: viewerIP, hostHeader: host
        )
    }
}
