## Why

TailRemote cannot be used in its normal Tailscale mode on the owner's deployed Headscale installation. macOS and Windows hosts refuse to start remote access because the tenant issues no HTTPS certificates, and the Linux host's attempt to publish over HTTPS is expected to fail for the same reason. Tenants should be able to reach their own machines using the installation as it is.

## What Changes

- On a tailnet that is not Tailscale's own (its name does not end in `.ts.net` or `.beta.tailscale.net`) and that offers no certificates, the host publishes itself on port 7443 through a private Tailscale Serve TCP route and speaks plain HTTP over it. Traffic stays inside the encrypted tailnet, and only tailnet devices are accepted, as today.
- The host shares its tailnet number address, such as `http://100.64.0.2:7443`, and shows the device name beside it. Real-device testing ruled out names: one-word names do not resolve on every Mac, and `prometheusags.ai` tells browsers to force HTTPS on full names.
- The peer list, control-direction check and wake requests use the same scheme and kind of address as the tailnet.
- If the tailnet later offers certificates, the host moves to HTTPS by itself.
- Setup and error messages stop pointing Headscale users to the Tailscale admin console.
- Tailscale's own tailnets behave exactly as before, including the request to enable HTTPS certificates.

## Capabilities

### New Capabilities

- `tailnet-access`: how a host publishes itself, finds peers and accepts viewers on a Tailscale tailnet or a Headscale tenant.

### Modified Capabilities

None. No specs exist yet.

## Impact

- Code: `macos/Sources/TailRemote` (TSAccess, Server, PeerDiscovery, UI text, app plist), `windows/host` and `windows/panel`, `linux/src`, `README.md`, `SECURITY.md`, `SKILL.md`.
- Size: no new libraries; every published host download stays under 1 MB.
- Cluster, DNS and Headscale fork: no change.
- Security trade-off: without certificates the viewer's browser cannot verify which machine answered. If the viewer's Tailscale is off and something else answers at that address, an imposter page could capture input. HTTPS on `.ts.net` tailnets keeps this protection.
- Feature trade-off: on plain HTTP, browsers withhold the clipboard API and keyboard lock, so clipboard sync falls back to manual copy and some system shortcuts stay with the viewer's device.

## Not in this change

- Turning on Headscale certificates (needs DNS delegation, an operator change, a credential, a network policy change and a redeploy).
- Choosing a Headscale login server inside TailRemote. Devices join with the Tailscale client.
- An operator view across tenants, or per-tenant access policy.
