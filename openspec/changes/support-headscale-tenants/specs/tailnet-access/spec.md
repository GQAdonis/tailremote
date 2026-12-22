## ADDED Requirements

### Requirement: Host is reachable on a tailnet without certificates
On a tailnet that is not Tailscale's own (its name ends in neither `.ts.net` nor `.beta.tailscale.net`) and that offers no HTTPS certificates, the host SHALL publish itself over HTTP through a private Tailscale Serve TCP route on port 7443, and SHALL share an address made of the device's tailnet IP address, shown with the device name.

#### Scenario: Viewer controls a host on the deployed tenant
- **WHEN** a host and a viewer are both joined to the `test` tenant and the viewer opens the address the host shares
- **THEN** the viewer page loads, the screen streams, and mouse and keyboard input control the host

#### Scenario: Viewer browser has visited the parent website
- **WHEN** the viewer's browser has already stored the HTTPS-only rule from `https://prometheusags.ai`
- **THEN** the shared address still opens the host

#### Scenario: Viewer cannot resolve tailnet names
- **WHEN** the viewer's device is on the tenant but cannot look up tailnet device names
- **THEN** the shared address still opens the host

#### Scenario: Tailscale is too old
- **WHEN** the installed Tailscale cannot pass the viewer's address over a TCP route
- **THEN** the host does not publish and asks the user to update Tailscale

### Requirement: Tailscale tailnets are unchanged
On a tailnet whose name ends in `.ts.net` or `.beta.tailscale.net`, or whose name is unknown, the host SHALL use HTTPS only.

#### Scenario: Certificates enabled
- **WHEN** a host starts on a `.ts.net` tailnet with certificates
- **THEN** it shares `https://<name>:7443` as before

#### Scenario: Certificates not enabled
- **WHEN** a macOS or Windows host starts on a `.ts.net` tailnet without certificates
- **THEN** it asks the user to enable HTTPS certificates and does not publish over HTTP

### Requirement: Host moves to HTTPS when certificates appear
The host SHALL replace its own HTTP route with an HTTPS route once the tailnet offers certificates.

#### Scenario: Tenant gains certificates
- **WHEN** a host publishing over HTTP finds that its tailnet now offers certificates
- **THEN** it removes its HTTP route, publishes over HTTPS and shares the HTTPS address

#### Scenario: Tailnet address changed
- **WHEN** the device's tailnet IP address changes while it is publishing over HTTP
- **THEN** the host shares the new address and refuses requests made to the old one

#### Scenario: New route fails
- **WHEN** the old route is removed but the new one cannot be created
- **THEN** the host reports that remote access is unavailable and retries

### Requirement: Only tailnet devices are accepted
Over HTTP, the host SHALL accept only connections that come from the local Tailscale process and state a tailnet source address, and only requests that are addressed to its shared address and, for actions that change state, come from the same origin.

#### Scenario: Connection without a viewer address
- **WHEN** a connection reaches the tenant listener without a valid PROXY line, or from a process other than Tailscale
- **THEN** it is closed or refused before any request is handled

#### Scenario: Viewer claims another address
- **WHEN** a viewer sends its own `X-Forwarded-For` header
- **THEN** the host ignores it and uses the address stated by Tailscale

#### Scenario: Request for another host name
- **WHEN** a request arrives with a host that is not the device's shared address
- **THEN** it is refused with status 403

#### Scenario: Action from another site
- **WHEN** a state-changing request carries an origin other than the address in use
- **THEN** it is refused with status 403

#### Scenario: Port already used or public
- **WHEN** a host on a tailnet using HTTP finds that port 7443 already serves another application or is open to the internet through Funnel
- **THEN** the host leaves that route alone and reports the conflict

### Requirement: Peer list works on a tenant
The host SHALL contact peers with the scheme its own tailnet uses.

#### Scenario: Two hosts on one tenant
- **WHEN** two updated hosts are online on the same tenant
- **THEN** each lists the other as available, and opening the entry reaches it

### Requirement: Guidance matches the tailnet
The host SHALL NOT send users of a tailnet that is not Tailscale's own to the Tailscale admin console.

#### Scenario: Connection problem on a tenant
- **WHEN** remote access fails on a Headscale tenant
- **THEN** the message names the problem without linking to the Tailscale admin console

### Requirement: Host stays sub-megabyte
Every published host download SHALL be smaller than 1 MB, and no new library SHALL be bundled.

#### Scenario: Release packages
- **WHEN** the macOS, Windows and Linux packages are built with this change
- **THEN** each is smaller than 1 MB
