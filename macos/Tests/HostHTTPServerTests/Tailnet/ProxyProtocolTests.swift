import Foundation
import XCTest
@testable import TailRemote

final class ProxyProtocolTests: XCTestCase {
    private func source(_ line: String) -> String? {
        ProxyProtocolHeader(line: Data(line.utf8))?.sourceIP
    }

    func testReadsTheAddressTailscaleStates() {
        XCTAssertEqual(source("PROXY TCP4 100.64.0.1 100.64.0.2 51234 17582"), "100.64.0.1")
        XCTAssertEqual(source("PROXY TCP6 fd7a:115c:a1e0::1 fd7a:115c:a1e0::2 51234 17582"), "fd7a:115c:a1e0::1")
        XCTAssertEqual(
            source("PROXY TCP6 FD7A:115C:A1E0:0:0:0:0:1 ::1 1 2"), "fd7a:115c:a1e0::1",
            "The address must compare equal to the one in Tailscale status"
        )
    }

    func testRefusesAnythingButAnExactLine() {
        for line in [
            "",
            "GET / HTTP/1.1",
            "PROXY UNKNOWN",
            "PROXY",
            "proxy TCP4 100.64.0.1 100.64.0.2 1 2",
            "PROXY UDP4 100.64.0.1 100.64.0.2 1 2",
            "PROXY TCP4 100.64.0.1 100.64.0.2 1",
            "PROXY TCP4 100.64.0.1 100.64.0.2 1 2 3",
            "PROXY TCP4  100.64.0.1 100.64.0.2 1 2",
            "PROXY TCP4 100.64.0.1 100.64.0.2 1 2 ",
            "PROXY\tTCP4 100.64.0.1 100.64.0.2 1 2",
            "PROXY TCP4 fd7a:115c:a1e0::1 100.64.0.2 1 2",
            "PROXY TCP6 100.64.0.1 100.64.0.2 1 2",
            "PROXY TCP4 100.64.0.1 host 1 2",
            "PROXY TCP4 100.64.1 100.64.0.2 1 2",
            "PROXY TCP4 100.64.0.1 100.64.0.2 65536 2",
            "PROXY TCP4 100.64.0.1 100.64.0.2 -1 2",
            "PROXY TCP4 100.64.0.1 100.64.0.2 +1 2",
            "PROXY TCP4 100.64.0.1 100.64.0.2 01 2",
            "PROXY TCP4 100.64.0.1\0 100.64.0.2 1 2",
            "PROXY TCP4 100.64.0.1 100.64.0.2 1 2\n"
        ] {
            XCTAssertNil(source(line), "Must refuse: \(line.debugDescription)")
        }
    }

    func testTailnetAddressRanges() {
        for address in ["100.64.0.0", "100.127.255.255", "fd7a:115c:a1e0::1", "fd7a:115c:a1e0:ab12::1"] {
            XCTAssertTrue(TailnetAddress.contains(address), address)
        }
        for address in [
            "100.63.255.255", "100.128.0.0", "127.0.0.1", "192.168.1.2", "8.8.8.8", "::1",
            "::ffff:100.64.0.1", "fd7a:115c:a1e1::1", "fe80::1", "macbookpro", "", "100.64.0.1 "
        ] {
            XCTAssertFalse(TailnetAddress.contains(address), address)
        }
    }

    func testURLHostPrefersIPv4AndBracketsIPv6() {
        XCTAssertEqual(TailnetAddress.urlHost(from: ["fd7a:115c:a1e0::2", "100.64.0.2"]), "100.64.0.2")
        XCTAssertEqual(TailnetAddress.urlHost(from: ["fd7a:115c:a1e0::2"]), "[fd7a:115c:a1e0::2]")
        XCTAssertNil(TailnetAddress.urlHost(from: ["192.168.1.2"]))
        XCTAssertNil(TailnetAddress.urlHost(from: []))
    }

    func testBonjourAdvertisesHTTPOnlyForTailnetAddresses() {
        XCTAssertTrue(DirectNetworkAdvertiser.isShareable(scheme: "https", host: "mac.tail12345.ts.net"))
        XCTAssertTrue(DirectNetworkAdvertiser.isShareable(scheme: "http", host: "100.64.0.2"))
        XCTAssertTrue(DirectNetworkAdvertiser.isShareable(scheme: "http", host: "[fd7a:115c:a1e0::2]"))
        XCTAssertFalse(DirectNetworkAdvertiser.isShareable(scheme: "http", host: "192.168.1.2"))
        XCTAssertFalse(DirectNetworkAdvertiser.isShareable(scheme: "http", host: "mac.example.com"))
        XCTAssertFalse(DirectNetworkAdvertiser.isShareable(scheme: nil, host: "100.64.0.2"))
    }
}
