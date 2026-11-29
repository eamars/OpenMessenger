---
name: page-owner
description: Page the owner on the Open Messenger, the pager on their desk, with one short message over the local Wi-Fi. Use when your work reaches something the owner must see or act on while they may be away from the screen - a long task or run finished (with its verdict), you are blocked on their decision or permission, or something they rely on broke. Not for progress updates. Self-contained - copy this folder into any project's skills.
---

# Page the owner

The owner has a pager on their desk: the Open Messenger, a small screen on the local network. A message you post plays a hello with your name, shows for 30 s, then waits in its list. Use it so they hear from you without watching the terminal.

## When

Page once, when your work reaches something they must see or act on:
- **Done:** a long task, build, test run or soak finished. Give the verdict (PASS or FAIL, what changed).
- **Blocked:** you need their decision, approval or a hand at the hardware, and you have stopped to wait.
- **Broken:** something they rely on failed and needs them (a device that will not come back, a service down).

Do not page for progress, for each step, or for anything you can decide yourself. One page per event; never page in a loop. If they are clearly in the conversation with you right now, they do not need a page.

## What to write

The screen is 128 x 64 pixels, four lines: about 40 Chinese or 60 Latin characters a screen. It wraps by itself and scrolls with the knob, so do not break lines to fit it. The owner reads Chinese and English: write in the language you and they are using.
- **`from`:** who you are, short: `Claude`, `Codex`, `CI`. The list shows about six characters of it. 1 to 32 bytes of UTF-8.
- **`text`:** start with the project, then the outcome, then what you need from them. One screen is best.
  - `open_messenger: gate 4 PASS. Ready for your review.`
  - `OpenTrickler: blocked. Flash the Pico W? I need your OK.`
  - `部署完成：测试全部通过。PR #42 等你看。`
- At most 2,000 bytes of UTF-8; a longer text is refused, never cut. A newline is kept. Emoji show as a box: leave them out.
- **Never put secrets in a page:** no passwords, keys, tokens or personal data. Anyone on the network can read the pager's screen and its list.

## How

`POST http://om-231c.local/api/v1/messages`, a JSON body `{"from": ..., "text": ...}`. The reply is `201 {"id": n}`, or `400 {"error": "<why>"}`.

PowerShell (7, and Windows PowerShell 5.1; the body sent as UTF-8 bytes keeps Chinese intact in both). In 5.1, a script file must be saved as UTF-8 with a BOM: without one, 5.1 reads the file in the ANSI code page and the Chinese arrives garbled. Commands run directly, or by `-EncodedCommand`, are fine:

```powershell
$body = @{ from = 'Claude'; text = 'open_messenger: gate 4 PASS. Ready for your review.' } | ConvertTo-Json -Compress
try { Invoke-RestMethod -Uri 'http://om-231c.local/api/v1/messages' -Method Post -ContentType 'application/json; charset=utf-8' -Body ([System.Text.Encoding]::UTF8.GetBytes($body)) -TimeoutSec 5 }
catch { "not taken: $($_.ErrorDetails.Message) $($_.Exception.Message)" }
```

It prints the reply (`id`), or for a refusal its reason, in both versions.

curl (bash, Git Bash, macOS, Linux):

```bash
curl -s -m 5 -X POST http://om-231c.local/api/v1/messages -H 'Content-Type: application/json' --data-binary @- <<'EOF'
{"from": "Claude", "text": "open_messenger: gate 4 PASS. Ready for your review."}
EOF
```

Python (standard library):

```python
import json, urllib.request
body = json.dumps({"from": "Claude", "text": "open_messenger: gate 4 PASS. Ready for your review."}).encode("utf-8")
request = urllib.request.Request("http://om-231c.local/api/v1/messages", data=body,
                                 headers={"Content-Type": "application/json"}, method="POST")
print(urllib.request.urlopen(request, timeout=5).read().decode())
```

## When it does not answer

- **`400`:** its `error` says what is wrong (too long, empty, not JSON). Fix that and post once more.
- **Anything else** (no answer in 5 s, the name does not resolve, another status such as `413` or `5xx`): the page was not taken, and the pager is off, not on this network, or in trouble. Do not retry in a loop: say in your reply to the owner that the page did not go through, and carry on.
- **The name:** `om-231c.local` is the owner's unit, found by mDNS. If a network does not resolve `.local` names, its address is on the pager (the list's title, then Menu, Wi-Fi). `GET http://om-231c.local/api/v1` describes the unit and its API.

## Checking a page

`GET /api/v1/messages` lists what the pager keeps, newest first; `GET /api/v1/screen` is the screen as a PNG, as the owner sees it. Look only if you need to: a `201` means it was taken.
