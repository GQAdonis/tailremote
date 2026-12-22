import Foundation
import XCTest
@testable import TailRemote

final class TenantListenerTests: XCTestCase {
    private static let authority = "100.64.0.2:7443"
    private static let origin = "http://\(authority)"
    private static let proxyLine = "PROXY TCP4 100.64.0.1 100.64.0.2 51234 17582\r\n"

    private var root: URL!
    private var servers: [(HostHTTPServer, Task<Void, Error>)] = []

    override func setUpWithError() throws {
        root = FileManager.default.temporaryDirectory
            .appendingPathComponent("TailRemote-tenant-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        try Data("<!doctype html><title>Tenant Test</title>".utf8)
            .write(to: root.appendingPathComponent("index.html"))
    }

    override func tearDown() async throws {
        for (server, task) in servers {
            await server.stop()
            task.cancel()
            _ = await task.result
        }
        servers = []
        if let root { try? FileManager.default.removeItem(at: root) }
    }

    private func makeServer(
        isTailscale: @escaping HostHTTPServer.TailscaleProxyVerifier = { _, _, _ in true }
    ) async throws -> (server: HostHTTPServer, main: UInt16, tenant: UInt16) {
        let server = HostHTTPServer(
            webRoot: root,
            port: 0,
            tenantPort: 0,
            handler: { request in
                try .json([
                    "clientIP": request.clientIP ?? "", "host": request.hostHeader ?? "",
                    "local": request.local, "direct": request.direct
                ])
            },
            createUpload: { _, _, _, _, _, _ in throw PlatformError("Unused.", status: 500) },
            downloadLookup: { _ in nil },
            tailscaleProxyVerifier: isTailscale
        )
        servers.append((server, Task { try await server.run() }))
        try await server.waitUntilListening()
        try await server.startTenantListener()
        await server.setRemoteURL(URL(string: Self.origin))
        let main = await server.listeningPort
        let tenant = await server.tenantListeningPort
        return (server, try XCTUnwrap(main), try XCTUnwrap(tenant))
    }

    private func request(
        _ path: String = "/api/status", method: String = "GET", host: String = TenantListenerTests.authority, headers: [String: String] = [:]
    ) -> String {
        "\(method) \(path) HTTP/1.1\r\nHost: \(host)\r\nContent-Length: 0\r\n"
            + headers.map { "\($0.key): \($0.value)\r\n" }.joined() + "\r\n"
    }

    private func send(_ wire: String, to port: UInt16) throws -> WireResponse {
        let client = try TCPClient(port: port)
        try client.write(wire)
        return try client.response()
    }

    private func assertClosedWithoutResponse(
        _ wire: String, port: UInt16, file: StaticString = #filePath, line: UInt = #line
    ) throws {
        XCTAssertThrowsError(try send(wire, to: port), "Expected no response", file: file, line: line)
    }

    func testViewerReachesHostWithTheAddressTailscaleStates() async throws {
        let (_, _, port) = try await makeServer()

        XCTAssertEqual(try send(Self.proxyLine + request("/"), to: port).status, 200)
        let response = try send(Self.proxyLine + request(headers: ["X-Forwarded-For": "100.64.0.77"]), to: port)

        XCTAssertEqual(response.status, 200)
        XCTAssertEqual(response.json["clientIP"] as? String, "100.64.0.1", "X-Forwarded-For must be ignored")
        XCTAssertEqual(response.json["host"] as? String, Self.authority)
        XCTAssertEqual(response.json["local"] as? Bool, false)
        XCTAssertEqual(response.json["direct"] as? Bool, false)
    }

    func testAddressAppliesToEveryRequestOnTheConnection() async throws {
        let (_, _, port) = try await makeServer()
        let client = try TCPClient(port: port)
        try client.write(Self.proxyLine)
        for _ in 0..<2 {
            try client.write(request())
            XCTAssertEqual(try client.response().json["clientIP"] as? String, "100.64.0.1")
        }
        // Only the first line of a connection is a PROXY line.
        try client.write("PROXY TCP4 100.64.0.9 100.64.0.2 1 2\r\n" + request())
        XCTAssertEqual(try client.response().status, 400)
    }

    func testConnectionWithoutAValidProxyLineIsClosed() async throws {
        let (_, _, port) = try await makeServer()
        for prefix in [
            "",
            "PROXY UNKNOWN\r\n",
            "PROXY TCP4 100.64.0.1 100.64.0.2 51234\r\n",
            "PROXY TCP4 203.0.113.7 100.64.0.2 51234 17582\r\n",
            "PROXY TCP4 127.0.0.1 100.64.0.2 51234 17582\r\n",
            "PROXY TCP4 " + String(repeating: "1", count: 200) + "\r\n"
        ] {
            try assertClosedWithoutResponse(prefix + request(), port: port)
        }
    }

    func testConnectionFromAnotherProcessIsClosed() async throws {
        let (_, _, port) = try await makeServer(isTailscale: { _, _, _ in false })
        try assertClosedWithoutResponse(Self.proxyLine + request(), port: port)
    }

    func testRealProcessCheckRefusesThisTestProcess() async throws {
        let (_, _, port) = try await makeServer(isTailscale: {
            TailscaleProxyPeer.isTrustedLoopbackProxy(clientIP: $0, clientPort: $1, serverPort: $2)
        })
        try assertClosedWithoutResponse(Self.proxyLine + request(), port: port)
    }

    func testProcessCheckReceivesTheTenantPort() async throws {
        let seen = PortRecorder()
        let (_, _, port) = try await makeServer(isTailscale: { _, _, serverPort in
            seen.record(serverPort)
            return true
        })
        XCTAssertEqual(try send(Self.proxyLine + request(), to: port).status, 200)
        XCTAssertEqual(seen.ports, [port])
    }

    func testSlowProxyLineIsClosedAtTheOverallDeadline() async throws {
        let server = TailHTTPServer(
            host: "127.0.0.1", port: 0,
            proxyPolicy: ProxyProtocolPolicy(verifyPeer: { _, _, _ in true }, headerTimeout: 0.5)
        )
        let task = Task { try await server.run { _ in .error("Must not be reached.", status: 500) } }
        try await server.waitUntilListening()
        let listening = await server.listeningPort
        let client = try TCPClient(port: try XCTUnwrap(listening))

        let started = Date()
        var isClosed = false
        for byte in Self.proxyLine.utf8 {
            // Each byte arrives well inside the limit; only the total is too slow.
            guard (try? client.write(Data([byte]))) != nil, !client.readable(milliseconds: 100) else {
                isClosed = true
                break
            }
        }
        XCTAssertTrue(isClosed)
        XCTAssertLessThan(Date().timeIntervalSince(started), 3)
        await server.stop()
        _ = await task.result
    }

    func testOnlyTheSharedAddressIsAccepted() async throws {
        let (server, main, port) = try await makeServer()
        for host in ["macbookpro:7443", "100.64.0.2", "100.64.0.3:7443", "127.0.0.1:\(port)", "evil.example:7443"] {
            XCTAssertEqual(try send(Self.proxyLine + request(host: host), to: port).status, 403, host)
        }
        let localClaim = [LocalKeyStore.headerName: server.localKey]
        XCTAssertEqual(
            try send(Self.proxyLine + request(host: "127.0.0.1:\(main)", headers: localClaim), to: port).status, 403,
            "A viewer can never act as a local request"
        )
        XCTAssertEqual(
            try send(request(headers: ["X-Forwarded-For": "100.64.0.1"]), to: main).status, 403,
            "The HTTPS listener must not accept the HTTP address"
        )
        XCTAssertEqual(
            try send(Self.proxyLine + request(headers: ["Tailscale-Funnel-Request": "?1"]), to: port).status, 403
        )
    }

    func testActionsRequireTheSameOrigin() async throws {
        let (_, _, port) = try await makeServer()
        for origin in [nil, "https://100.64.0.2:7443", "http://evil.example", "http://100.64.0.2", "null"] as [String?] {
            let headers = origin.map { ["Origin": $0] } ?? [:]
            let response = try send(Self.proxyLine + request("/api/offer", method: "POST", headers: headers), to: port)
            XCTAssertEqual(response.status, 403, origin ?? "no origin")
        }
        let accepted = request("/api/offer", method: "POST", headers: ["Origin": Self.origin])
        XCTAssertEqual(try send(Self.proxyLine + accepted, to: port).status, 200)
    }

    func testOldAddressIsRefusedAfterAChange() async throws {
        let (server, _, port) = try await makeServer()
        await server.setRemoteURL(URL(string: "http://100.64.0.9:7443"))
        XCTAssertEqual(try send(Self.proxyLine + request(), to: port).status, 403)
        XCTAssertEqual(try send(Self.proxyLine + request(host: "100.64.0.9:7443"), to: port).status, 200)
    }

    func testReconnectingAnswers503() async throws {
        let (server, _, port) = try await makeServer()
        await server.markRemoteUnavailable()
        let response = try send(Self.proxyLine + request(), to: port)
        XCTAssertEqual(response.status, 503)
        XCTAssertEqual(response.headers["retry-after"], "5")
    }

    func testMovingToHTTPSStopsTheTenantListener() async throws {
        let (server, _, port) = try await makeServer()
        await server.setRemoteURL(URL(string: "https://mac.test.example.com:7443"))
        let stopped = await server.tenantListeningPort
        XCTAssertNil(stopped)
        XCTAssertThrowsError(try TCPClient(port: port))
    }

    func testStartingTwiceKeepsTheSameListener() async throws {
        let (server, _, port) = try await makeServer()
        try await server.startTenantListener()
        let current = await server.tenantListeningPort
        XCTAssertEqual(current, port)
    }

    func testPortInUseIsReported() async throws {
        let (_, _, taken) = try await makeServer()
        let second = HostHTTPServer(
            webRoot: root, port: 0, tenantPort: taken,
            handler: { _ in .error("Unused.", status: 500) },
            createUpload: { _, _, _, _, _, _ in throw PlatformError("Unused.", status: 500) },
            downloadLookup: { _ in nil }
        )
        do {
            try await second.startTenantListener()
            XCTFail("Expected the taken port to be reported")
        } catch {
            XCTAssertTrue(error.localizedDescription.contains("local port \(taken)"), error.localizedDescription)
        }
        let port = await second.tenantListeningPort
        XCTAssertNil(port)
    }
}

private final class PortRecorder: @unchecked Sendable {
    private let lock = NSLock()
    private var recorded: [UInt16] = []
    var ports: [UInt16] { lock.withLock { recorded } }
    func record(_ port: UInt16) { lock.withLock { recorded.append(port) } }
}
