import Foundation

/// How devices on this tailnet reach each other's TailRemote.
enum TailnetScheme: Sendable {
    case https
    case http

    private static let tailscaleSuffixes = ["ts.net", "beta.tailscale.net"]

    /// HTTP is chosen only for a named tailnet that is not Tailscale's own and offers no certificates.
    /// An unknown name counts as Tailscale's own, so HTTP is never chosen by accident.
    init(magicDNSSuffix: String?, certDomains: [String]) {
        let suffix = (magicDNSSuffix ?? "")
            .trimmingCharacters(in: CharacterSet(charactersIn: ". "))
            .lowercased()
        let isTailscaleOwned = Self.tailscaleSuffixes.contains { suffix == $0 || suffix.hasSuffix("." + $0) }
        self = certDomains.isEmpty && !suffix.isEmpty && !isTailscaleOwned ? .http : .https
    }
}

extension TSAccess.AccessError {
    static let updateRequired = TSAccess.AccessError("Update Tailscale to use TailRemote on this network.")
}

/// Publishing over HTTP on a tailnet without certificates, such as a Headscale tenant.
/// Tailscale forwards the TCP port and states each viewer's address with the PROXY protocol.
extension TSAccess {
    /// Loopback port of the listener that accepts only connections forwarded by Tailscale.
    static let tenantPort: UInt16 = 17582

    enum HTTPRouteState: Equatable {
        case ready
        case missing
        /// TailRemote's own route of another kind. Tailscale cannot change it in place.
        case replace(flag: String)
    }

    static func evaluateHTTPRoute(
        _ config: [String: Any],
        remotePort: Int = remotePort,
        localPort: UInt16 = localPort,
        tenantPort: UInt16 = tenantPort
    ) throws -> HTTPRouteState {
        let portSuffix = ":\(remotePort)"
        let funnels = config["AllowFunnel"] as? [String: Any] ?? [:]
        guard !funnels.keys.contains(where: { $0.hasSuffix(portSuffix) && JSONObject.bool(funnels, $0) == true }) else {
            throw AccessError("Tailscale port \(remotePort) is public. TailRemote requires a private Serve route.")
        }
        let conflict = AccessError("Tailscale port \(remotePort) already serves a different application.")
        let webEntries = (config["Web"] as? [String: Any] ?? [:]).filter { $0.key.hasSuffix(portSuffix) }
        guard webEntries.values.allSatisfy({ isOwnServeWebEntry($0, localPort: localPort) }) else { throw conflict }

        let tcpRoutes = config["TCP"] as? [String: Any] ?? [:]
        // Another route to this listener may lack the PROXY setting, and its clients could then invent an address.
        let hasOtherRoute = tcpRoutes.contains { port, route in
            port != String(remotePort)
                && (route as? [String: Any]).map { isTenantTarget($0["TCPForward"], tenantPort: tenantPort) } == true
        }
        guard !hasOtherRoute else {
            throw AccessError("Another Tailscale route leads to TailRemote's private port \(tenantPort). Remove that route.")
        }
        guard let rawRoute = tcpRoutes[String(remotePort)] else { return .missing }
        guard let route = rawRoute as? [String: Any] else { throw conflict }
        if isOwnTCPForward(route, tenantPort: tenantPort) {
            return JSONObject.int(route, "ProxyProtocol") == 1 ? .ready : .replace(flag: "--tcp=\(remotePort)")
        }
        guard JSONObject.bool(route, "HTTPS") == true, !webEntries.isEmpty else { throw conflict }
        return .replace(flag: "--https=\(remotePort)")
    }

    private static func isOwnTCPForward(_ route: [String: Any], tenantPort: UInt16) -> Bool {
        (route["TerminateTLS"] as? String ?? "").isEmpty && isTenantTarget(route["TCPForward"], tenantPort: tenantPort)
    }

    private static func isTenantTarget(_ target: Any?, tenantPort: UInt16) -> Bool {
        guard let target = target as? String else { return false }
        return target == "127.0.0.1:\(tenantPort)" || target == "localhost:\(tenantPort)"
    }

    static func publishHTTP(online: Bool, cli: String) throws {
        let state = try evaluateHTTPRoute(readServeConfig(cli: cli))
        guard state != .ready else { return }
        guard online else { throw AccessError.reconnectingUnconfigured }
        if case .replace(let flag) = state { try turnOffRoute(flag, cli: cli) }

        do {
            _ = try run(
                cli,
                ["serve", "--bg", "--tcp=\(remotePort)", "--proxy-protocol=1", "tcp://127.0.0.1:\(tenantPort)"],
                preservesRemoteOriginOnFailure: false
            )
        } catch let error as AccessError where isUnknownProxyProtocolFlag(error) {
            throw AccessError.updateRequired
        }
        // A Tailscale service older than its command-line tool drops the PROXY setting without an error.
        switch try evaluateHTTPRoute(readServeConfig(cli: cli)) {
        case .ready:
            return
        case .missing:
            throw AccessError("Tailscale did not publish TailRemote.", isTransient: true)
        case .replace(let flag):
            try turnOffRoute(flag, cli: cli)
            throw AccessError.updateRequired
        }
    }

    /// Returns the Serve configuration without TailRemote's own HTTP route, which HTTPS replaces.
    static func removingOwnHTTPRoute(
        from config: [String: Any], online: Bool, cli: String
    ) throws -> [String: Any] {
        guard let route = (config["TCP"] as? [String: Any])?[String(remotePort)] as? [String: Any],
              isOwnTCPForward(route, tenantPort: tenantPort) else { return config }
        guard online else { throw AccessError.reconnectingUnconfigured }
        try turnOffRoute("--tcp=\(remotePort)", cli: cli)
        return try readServeConfig(cli: cli)
    }

    private static func turnOffRoute(_ flag: String, cli: String) throws {
        _ = try run(cli, ["serve", flag, "off"], preservesRemoteOriginOnFailure: false)
    }

    private static func isUnknownProxyProtocolFlag(_ error: AccessError) -> Bool {
        let message = error.errorDescription ?? ""
        return message.contains("not defined") && message.contains("proxy-protocol")
    }
}
