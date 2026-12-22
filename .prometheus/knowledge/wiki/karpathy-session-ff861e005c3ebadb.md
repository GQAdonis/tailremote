---
type: SessionRecord
id: karpathy-session-ff861e005c3ebadb
title: Karpathy session ff861e005c3e
tags:
- karpathy
- session-learning
sources:
- resource: session:55cf7c20-16be-4a53-b249-7d04a19b5f6a
generated:
  by: pk/1.11.0
  at: 2026-12-22T04:36:53.397920+00:00
created_at: 2026-12-22T04:36:53.397920+00:00
updated_at: 2026-12-22T04:36:53.397920+00:00
revision: 0
---

## Delta

Your command worked: both Macs are on the tenant. What's failing is only the Mac mini turning the name `macbookpro` into its address, `100.64.0.2`.

It doesn't look like a problem with the tenant itself. This Mac gets its DNS settings from the same tenant, and it can look up both `macbookpro` and `traviss-mac-mini`. So the cause is probably on the mini: Tailscale's DNS not being applied, a different Tailscale version, or the browser using its own DNS or remembering an earlier failure.

**On the Mac mini, paste this into Terminal.** It only reads information and changes nothing:

```
tailscale version | head -1
which -a tailscale
tailscale dns status | head -30
echo "--- 1. Mac's own lookup"
dscacheutil -q host -a name macbookpro
dscacheutil -q host -a name macbookpro.test.ts.prometheusags.ai
echo "--- 2. asking Tailscale directly"
dig +short +time=3 +tries=1 @100.100.100.100 macbookpro.test.ts.prometheusags.ai
echo "--- 3. page by short name"
curl -sS -m 8 -o /dev/null -w '%{http_code}\n' http://macbookpro:7443/
echo "--- 4. page, skipping name lookup"
curl -sS -m 8 -o /dev/null -w '%{http_code}\n' --resolve macbookpro:7443:100.64.0.2 http://macbookpro:7443/
scutil --dns | head -20
```

Send me everything it prints, and tell me which browser showed the error. Here's what I'll be looking for:

- **3 prints `200`:** the Mac can find the name, so the problem is in the browser.
- **3 fails but 4 prints `200`:** the connection works, and only the mini's DNS needs fixing.
- **Both fail:** something other than the name is also blocking the connection.

This matters for the design too: TailRemote was going to give people that short address, so I won't start the code until we know why it failed here.

## Root Cause

No explicit root-cause section was captured; preserve this as a session record, not an inferred diagnosis.

## Corrective Actions

Review and promote only reusable findings.

## Session Metadata

- Harness: claude-code
- Session: 55cf7c20-16be-4a53-b249-7d04a19b5f6a
- Captured: 2026-12-22T04:36:52.187646Z
- Project: /Volumes/T7/Projects/references/tailremote

## Changed Paths

- .agent-team/
- .agents/
- .claude/
- .codex/
- .kbd-orchestrator/
- .kimi-code/
- .minimax/
- .opencode/
- AGENTS.md
- CLAUDE.md
- PRODUCT.md
- openspec/
