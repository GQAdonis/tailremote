---
type: SessionRecord
id: karpathy-session-ee57aa3c51d42320
title: Karpathy session ee57aa3c51d4
tags:
- karpathy
- session-learning
sources:
- resource: session:55cf7c20-16be-4a53-b249-7d04a19b5f6a
generated:
  by: pk/1.11.0
  at: 2026-12-22T04:19:23.763365+00:00
created_at: 2026-12-22T04:19:23.763365+00:00
updated_at: 2026-12-22T04:19:23.763365+00:00
revision: 0
---

## Delta

The test page is live on the `test` tenant, and your deployed Headscale serves it over plain HTTP with no cluster changes. **This Mac is still the only device I can see on the tenant**, so the test that matters is waiting for a second one.

| Address, opened from this Mac with `curl` | Result |
|---|---|
| `http://macbookpro:7443` | Works |
| `http://macbookpro.test.ts.prometheusags.ai:7443` | Works |
| `http://100.64.0.2:7443` | 404, as expected: this kind of route only answers to names |

This doesn't yet show that the short name works from another device or in a real browser.

## What you need to do
1. Join a second device to the tenant with your own key; please don't paste the key here. A phone is the most useful, since short names are least certain there. In the Tailscale app, choose the custom or alternate server option and enter `https://test.prometheusags.ai`. On a computer, run `tailscale up --login-server https://test.prometheusags.ai`. If the device already uses another Tailscale network, this moves it off that one while you test.
2. With Tailscale connected, open `http://macbookpro:7443`, typing the `http://` part.
3. Then try `http://macbookpro.test.ts.prometheusags.ai:7443`. It may fail in a browser that has visited `https://prometheusags.ai`, because that site forces HTTPS on its subdomains.
4. Tell me what each address showed. A working page says "It works" and lists the address and which browser features are available.

## While it's running
- **Who can see it:** only devices on the `test` tenant; it isn't on the public internet. It's a fixed page that can't control this Mac.
- **What it records:** the time, address used, device IP and browser type of each visit, so I can confirm your results.
- **When it stops:** I'll take it down after your test, or whenever you say. It also stops if this session closes or the Mac restarts, and the Mac needs to stay awake.

I haven't started any TailRemote code. If the short name works on your devices, I'll begin with the macOS host. If it fails on one you care about, we'll need to rethink the address first.

## Root Cause

No explicit root-cause section was captured; preserve this as a session record, not an inferred diagnosis.

## Corrective Actions

Review and promote only reusable findings.

## Session Metadata

- Harness: claude-code
- Session: 55cf7c20-16be-4a53-b249-7d04a19b5f6a
- Captured: 2026-12-22T04:12:00.267665Z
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
