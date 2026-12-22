import Foundation
import XCTest
@testable import TailRemote

final class TSAccessTenantTests: XCTestCase {
    private static let ownRoute = #"{"TCP":{"7443":{"TCPForward":"127.0.0.1:17582","ProxyProtocol":1}}}"#
    private static let ownRouteWithoutProxy = #"{"TCP":{"7443":{"TCPForward":"127.0.0.1:17582"}}}"#
    private static let ownHTTPSRoute = """
    {"TCP":{"7443":{"HTTPS":true}},"Web":{"mac.test.example.com:7443":{"Handlers":{"/":{"Proxy":"http://127.0.0.1:17581"}}}}}
    """
    private static let publishCall = "serve --bg --tcp=7443 --proxy-protocol=1 tcp://127.0.0.1:17582"
    private static let publishHTTPSCall = "serve --bg --https=7443 http://127.0.0.1:17581"

    private var tempDir: URL!

    override func setUpWithError() throws {
        tempDir = FileManager.default.temporaryDirectory
            .appendingPathComponent("TSAccessTenantTests-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: tempDir, withIntermediateDirectories: true)
    }

    override func tearDownWithError() throws {
        if let tempDir { try? FileManager.default.removeItem(at: tempDir) }
    }

    // MARK: - Fixtures

    private func status(
        suffix: String? = "test.example.com",
        certDomains: [String] = [],
        addresses: [String] = ["100.64.0.2", "fd7a:115c:a1e0::2"],
        online: Bool = true
    ) throws -> Data {
        var status: [String: Any] = [
            "BackendState": "Running", "TUN": true, "CertDomains": certDomains,
            "Self": [
                "ID": "self-1", "HostName": "mac", "DNSName": "mac.\(suffix ?? "unknown").", "OS": "macOS",
                "TailscaleIPs": addresses, "Online": online
            ] as [String: Any],
            "Peer": ["key": [
                "ID": "peer-1", "HostName": "mini", "DNSName": "mini.\(suffix ?? "unknown").", "OS": "macOS",
                "TailscaleIPs": ["100.64.0.1"], "Online": true
            ] as [String: Any]]
        ]
        if let suffix { status["CurrentTailnet"] = ["MagicDNSSuffix": suffix] }
        return try JSONSerialization.data(withJSONObject: status)
    }

    /// A Tailscale stand-in that remembers its Serve routes and logs every call.
    private func makeCLI(
        status: Data, serve: String = "{}", published: String = TSAccessTenantTests.ownRoute, publishError: String? = nil
    ) throws -> String {
        let write: (String, Data) throws -> String = { name, data in
            let url = self.tempDir.appendingPathComponent(name)
            try data.write(to: url)
            return url.path
        }
        let statusFile = try write("status.json", status)
        let serveFile = try write("serve.json", Data(serve.utf8))
        let publishedFile = try write("published.json", Data(published.utf8))
        let errorFile = try write("error.txt", Data((publishError ?? "").utf8))
        let script = """
        #!/bin/sh
        printf '%s\\n' "$*" >> "\(tempDir.path)/calls.log"
        case "$*" in
          "status --json") cat "\(statusFile)" ;;
          "serve status --json") cat "\(serveFile)" ;;
          "serve --bg "*)
            if [ -s "\(errorFile)" ]; then cat "\(errorFile)" >&2; exit 1; fi
            cp "\(publishedFile)" "\(serveFile)" ;;
          "serve --"*" off") printf '{}' > "\(serveFile)" ;;
          *) exit 1 ;;
        esac
        """
        let path = try write("mock-tailscale", Data(script.utf8))
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: path)
        return path
    }

    /// The calls that change Serve routes, in order.
    private func routeChanges() throws -> [String] {
        try String(contentsOf: tempDir.appendingPathComponent("calls.log"), encoding: .utf8)
            .split(separator: "\n").map(String.init)
            .filter { $0.hasPrefix("serve --") }
    }

    private func config(_ json: String) throws -> [String: Any] { try JSONObject.decode(Data(json.utf8)) }

    // MARK: - Scheme

    func testSchemeTable() {
        let rows: [(suffix: String?, certs: [String], expected: TailnetScheme)] = [
            ("test.example.com", ["mac.test.example.com"], .https),
            ("tail12345.ts.net", ["mac.tail12345.ts.net"], .https),
            ("tail12345.ts.net", [], .https),
            ("Tail12345.TS.NET.", [], .https),
            ("user.beta.tailscale.net", [], .https),
            (nil, [], .https),
            ("", [], .https),
            ("test.example.com", [], .http),
            ("test.example.com.", [], .http),
            ("evilts.net", [], .http),
            ("ts.net.example.com", [], .http)
        ]
        for row in rows {
            XCTAssertEqual(
                TailnetScheme(magicDNSSuffix: row.suffix, certDomains: row.certs), row.expected,
                "\(row.suffix ?? "nil") certs=\(row.certs)"
            )
        }
    }

    func testTenantStatusSharesNumberAddresses() throws {
        let validated = try TSAccess.validateStatus(data: status())
        XCTAssertEqual(validated.scheme, .http)
        XCTAssertEqual(validated.url.absoluteString, "http://100.64.0.2:7443")
        XCTAssertEqual(validated.peers.first?.url?.absoluteString, "http://100.64.0.1:7443")
        XCTAssertEqual(validated.peers.first?.dnsName, "mini.test.example.com")

        let ipv6Only = try TSAccess.validateStatus(data: status(addresses: ["fd7a:115c:a1e0::2"]))
        XCTAssertEqual(ipv6Only.url.absoluteString, "http://[fd7a:115c:a1e0::2]:7443")
    }

    func testTenantWithCertificatesUsesNames() throws {
        let validated = try TSAccess.validateStatus(data: status(certDomains: ["mac.test.example.com"]))
        XCTAssertEqual(validated.url.absoluteString, "https://mac.test.example.com:7443")
        XCTAssertEqual(validated.peers.first?.url?.absoluteString, "https://mini.test.example.com:7443")
    }

    func testTailscaleTailnetWithoutCertificatesStillAsksForThem() throws {
        for suffix in ["tail12345.ts.net", nil] {
            XCTAssertThrowsError(try TSAccess.validateStatus(data: status(suffix: suffix))) { error in
                XCTAssertTrue(error.localizedDescription.contains("login.tailscale.com/admin/dns"))
            }
        }
    }

    func testTenantErrorsNeverMentionTheAdminConsole() throws {
        XCTAssertThrowsError(try TSAccess.validateStatus(data: status(addresses: ["192.168.1.2"]))) { error in
            XCTAssertEqual(error.localizedDescription, "Tailscale address unavailable.")
        }
        XCTAssertFalse(TSAccess.AccessError.updateRequired.localizedDescription.contains("login.tailscale.com"))
    }

    // MARK: - Route recognition

    func testRecognisesRoutes() throws {
        XCTAssertEqual(try TSAccess.evaluateHTTPRoute([:]), .missing)
        XCTAssertEqual(try TSAccess.evaluateHTTPRoute(config(Self.ownRoute)), .ready)
        XCTAssertEqual(
            try TSAccess.evaluateHTTPRoute(config(Self.ownRouteWithoutProxy)), .replace(flag: "--tcp=7443")
        )
        XCTAssertEqual(try TSAccess.evaluateHTTPRoute(config(Self.ownHTTPSRoute)), .replace(flag: "--https=7443"))
        XCTAssertEqual(
            try TSAccess.evaluateHTTPRoute(config(#"{"TCP":{"443":{"HTTPS":true}}}"#)), .missing,
            "Other ports are not our concern"
        )
    }

    func testLeavesOtherRoutesAlone() throws {
        for json in [
            #"{"TCP":{"7443":{"TCPForward":"127.0.0.1:5432"}}}"#,
            #"{"TCP":{"7443":{"TCPForward":"127.0.0.1:17581"}}}"#,
            #"{"TCP":{"7443":{"TCPForward":"127.0.0.1:17582","TerminateTLS":"mac.test.example.com"}}}"#,
            #"{"TCP":{"7443":{"HTTP":true}}}"#,
            #"{"TCP":{"7443":{"HTTPS":true}}}"#,
            #"{"TCP":{"7443":{"HTTPS":true}},"Web":{"mac:7443":{"Handlers":{"/":{"Proxy":"http://127.0.0.1:3000"}}}}}"#
        ] {
            let cli = try makeCLI(status: status(), serve: json)
            XCTAssertThrowsError(try TSAccess.configure(cli: cli), json) { error in
                XCTAssertEqual(
                    error.localizedDescription, "Tailscale port 7443 already serves a different application."
                )
            }
        }
        XCTAssertEqual(try routeChanges(), [])
    }

    func testRefusesAnotherRouteToThePrivatePort() throws {
        let cli = try makeCLI(
            status: status(),
            serve: #"{"TCP":{"7443":{"TCPForward":"127.0.0.1:17582","ProxyProtocol":1},"9000":{"TCPForward":"localhost:17582"}}}"#
        )
        XCTAssertThrowsError(try TSAccess.configure(cli: cli)) { error in
            XCTAssertTrue(error.localizedDescription.contains("private port 17582"))
            XCTAssertFalse(TSAccess.preservesRemoteOriginOnError(error))
        }
        XCTAssertEqual(try routeChanges(), [])
    }

    func testLeavesPublicRouteAlone() throws {
        let cli = try makeCLI(
            status: status(),
            serve: #"{"AllowFunnel":{"mac.test.example.com:7443":true},"TCP":{"7443":{"TCPForward":"127.0.0.1:17582","ProxyProtocol":1}}}"#
        )
        XCTAssertThrowsError(try TSAccess.configure(cli: cli)) { error in
            XCTAssertTrue(error.localizedDescription.contains("is public"))
        }
        XCTAssertEqual(try routeChanges(), [])
    }

    // MARK: - Publishing

    func testPublishesOnceAndThenKeepsTheRoute() throws {
        let cli = try makeCLI(status: status())
        XCTAssertEqual(try TSAccess.configure(cli: cli).url.absoluteString, "http://100.64.0.2:7443")
        XCTAssertEqual(try TSAccess.configure(cli: cli).url.absoluteString, "http://100.64.0.2:7443")
        XCTAssertEqual(try routeChanges(), [Self.publishCall])
    }

    func testReplacesItsOwnHTTPSRoute() throws {
        let cli = try makeCLI(status: status(), serve: Self.ownHTTPSRoute)
        _ = try TSAccess.configure(cli: cli)
        XCTAssertEqual(try routeChanges(), ["serve --https=7443 off", Self.publishCall])
    }

    func testMovesToHTTPSWhenCertificatesAppear() throws {
        let cli = try makeCLI(
            status: status(certDomains: ["mac.test.example.com"]), serve: Self.ownRoute, published: Self.ownHTTPSRoute
        )
        XCTAssertEqual(try TSAccess.configure(cli: cli).url.absoluteString, "https://mac.test.example.com:7443")
        XCTAssertEqual(try routeChanges(), ["serve --tcp=7443 off", Self.publishHTTPSCall])
    }

    func testFailedSwitchIsReportedAndRetriedLater() throws {
        let failing = try makeCLI(status: status(), serve: Self.ownHTTPSRoute, publishError: "serve failed")
        XCTAssertThrowsError(try TSAccess.configure(cli: failing)) { error in
            XCTAssertTrue(TSAccess.isTransientError(error))
            XCTAssertFalse(TSAccess.preservesRemoteOriginOnError(error), "The old address must stop being shared")
        }
        try Data().write(to: tempDir.appendingPathComponent("error.txt"))
        XCTAssertNoThrow(try TSAccess.configure(cli: failing))
        XCTAssertEqual(try routeChanges(), ["serve --https=7443 off", Self.publishCall, Self.publishCall])
    }

    func testOfflineDeviceDoesNotChangeRoutes() throws {
        let unpublished = try makeCLI(status: status(online: false))
        XCTAssertThrowsError(try TSAccess.configure(cli: unpublished)) { error in
            XCTAssertEqual(error as? TSAccess.AccessError, .reconnectingUnconfigured)
        }
        let published = try makeCLI(status: status(online: false), serve: Self.ownRoute)
        XCTAssertFalse(try TSAccess.configure(cli: published).online)
        XCTAssertEqual(try routeChanges(), [])
    }

    func testOldTailscaleAsksForAnUpdate() throws {
        let cli = try makeCLI(
            status: status(), publishError: "flag provided but not defined: -proxy-protocol"
        )
        XCTAssertThrowsError(try TSAccess.configure(cli: cli)) { error in
            XCTAssertEqual(error as? TSAccess.AccessError, .updateRequired)
        }
    }

    func testRouteWithoutViewerAddressIsRemoved() throws {
        let cli = try makeCLI(status: status(), published: Self.ownRouteWithoutProxy)
        XCTAssertThrowsError(try TSAccess.configure(cli: cli)) { error in
            XCTAssertEqual(error as? TSAccess.AccessError, .updateRequired)
        }
        XCTAssertEqual(try routeChanges(), [Self.publishCall, "serve --tcp=7443 off"])
    }

    // MARK: - Peers

    func testPeerListAndWakeCacheKeepTheDeviceName() throws {
        let node = try XCTUnwrap(TSAccess.validateStatus(data: status()).peers.first)
        let lan = LANInterface(mac: "AA:BB:CC:DD:EE:01", ip: "192.168.1.5", broadcast: "192.168.1.255", subnet: "192.168.1.0/24")
        let peer = DesktopPeer(id: node.ID, name: "Mini", available: true, url: node.url, dnsName: node.dnsName, lan: [lan])

        let row = try XCTUnwrap(PeerDiscovery.peersJSONPayload(peers: [peer], nodes: [node]).first)
        XCTAssertEqual(row["url"] as? String, "http://100.64.0.1:7443")
        XCTAssertEqual(row["dns"] as? String, "mini.test.example.com")

        let cache = tempDir.appendingPathComponent("settings.json")
        WakeOnLAN.cacheOnlinePeers([peer], to: cache)
        XCTAssertEqual(WakeOnLAN.findCachedPeer(matching: "mini.test.example.com", from: cache)?.id, node.ID)
    }
}
