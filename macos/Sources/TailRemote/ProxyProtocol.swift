import Darwin
import Foundation

/// Addresses Tailscale and Headscale hand out: 100.64.0.0/10 and fd7a:115c:a1e0::/48.
enum TailnetAddress {
    private static let ipv6Prefix: [UInt8] = [0xfd, 0x7a, 0x11, 0x5c, 0xa1, 0xe0]

    static func contains(_ address: String) -> Bool {
        if let bytes = parse(address, family: AF_INET) {
            return bytes[0] == 100 && (bytes[1] & 0xC0) == 64
        }
        if let bytes = parse(address, family: AF_INET6) {
            return bytes.starts(with: ipv6Prefix)
        }
        return false
    }

    /// The host part of a shareable URL: the IPv4 address, or the bracketed IPv6 address if there is no IPv4.
    static func urlHost(from addresses: [String]) -> String? {
        let usable = addresses.filter(contains)
        if let ipv4 = usable.first(where: { !$0.contains(":") }) { return ipv4 }
        return usable.first.map { "[\($0)]" }
    }

    /// Returns the address in its canonical text form, so it compares equal to the addresses Tailscale reports.
    static func canonical(_ address: String, family: Int32) -> String? {
        guard var raw = parse(address, family: family) else { return nil }
        var text = [CChar](repeating: 0, count: Int(INET6_ADDRSTRLEN))
        guard inet_ntop(family, &raw, &text, socklen_t(text.count)) != nil else { return nil }
        return String(cString: text)
    }

    private static func parse(_ address: String, family: Int32) -> [UInt8]? {
        var raw = [UInt8](repeating: 0, count: family == AF_INET ? 4 : 16)
        return inet_pton(family, address, &raw) == 1 ? raw : nil
    }
}

/// The single PROXY protocol v1 line Tailscale writes before forwarding a TCP connection.
struct ProxyProtocolHeader: Equatable {
    /// Longest valid v1 line, including CRLF.
    static let maxLength = 107

    let sourceIP: String

    /// `line` excludes the trailing CRLF. Anything but an exact TCP4 or TCP6 line is refused.
    init?(line: Data) {
        guard line.allSatisfy({ $0 >= 0x20 && $0 < 0x7F }) else { return nil }
        let fields = String(decoding: line, as: UTF8.self)
            .split(separator: " ", omittingEmptySubsequences: false)
            .map(String.init)
        guard fields.count == 6, fields[0] == "PROXY" else { return nil }
        let family: Int32
        switch fields[1] {
        case "TCP4": family = AF_INET
        case "TCP6": family = AF_INET6
        default: return nil
        }
        guard let source = TailnetAddress.canonical(fields[2], family: family),
              TailnetAddress.canonical(fields[3], family: family) != nil,
              Self.isPort(fields[4]), Self.isPort(fields[5]) else { return nil }
        self.sourceIP = source
    }

    private static func isPort(_ field: String) -> Bool {
        guard let port = UInt16(field) else { return false }
        return String(port) == field
    }
}

/// Makes a listener refuse every connection that Tailscale did not forward from a tailnet device.
struct ProxyProtocolPolicy: Sendable {
    static let defaultHeaderTimeout: TimeInterval = 5

    /// Receives the connecting process's loopback address and port, and the listener's port.
    let verifyPeer: @Sendable (_ clientIP: String, _ clientPort: UInt16, _ serverPort: UInt16) -> Bool
    var headerTimeout: TimeInterval = defaultHeaderTimeout
}
