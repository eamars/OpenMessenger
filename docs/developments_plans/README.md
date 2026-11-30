# Development plans

This folder holds the firmware's architecture decision records (ADRs): what was decided, why, and plans not yet built. It is not the authority for current behaviour; that lives in the source, `sdkconfig.defaults*` and `docs/technical_brief.md`.

This index says only where each ADR stands. How it got there (device captures, readings, review verdicts) is in the ADR's folder, in its `progress.md` when it has one.

Status: **Draft**, being discussed, not approved. **Decided**, approved and not built. **Open**, partly built, with the part under "Left" still to do. **Built**, built, flashed and verified on the device, nothing left. **Stopped**, tried or measured and given up, with the reason in its README; what it built for the product is removed. **Archived**, removed from the tree (`git log --all -- docs/developments_plans/<folder>` brings it back).

How an ADR is written: in plain words and good intent. What we want, the owner's direction, what we know (measured facts, checked in the code), what we will do and why, and how the device shows it works; `progress.md` records what was built and measured. No mandatory sections, stage checklists, sign-offs or agent rules.

How an ADR is worked:
- **Approval first.** Work on an ADR starts when the owner approves it.
- **One at a time.** One ADR is open at a time: every step of one is Built before the next starts. Functional changes and dependency updates are separate ADRs that never cross over.
- **Stage gates, not small ADRs.** A large ADR is built in gates inside it. A gate is approved and built on its own and may be merged by a PR of its own; the ADR stays Open until its last gate.
- **Close before the PR.** An ADR is closed (Built, in its README, its progress and this index) in its own branch before its PR is opened, so a merge never leaves it Open.
- **Every open item has an exit.** An Open ADR, a wait or a question names what closes it, not a date.

| ADR | Title | Status | Left | Decision | Where |
|---|---|---|---|---|---|
| 001 | The pager: messages from agents on the mini 12864 | Built | Approved 2026-11-23 with the recommended answers. Gate 1 (board bring-up) Built 2026-11-23, checked by the owner. Gate 2 (the pager without a network) Built 2026-11-23, checked by the owner. Built 2026-11-23, all four gates: board bring-up; the pager without a network; agents post over Wi-Fi (set up again by the owner, the QR code kept); the skill `page-owner`, proven by a fresh agent paging from another repository. Nothing left | Agents post over Wi-Fi (HTTP, JSON; text up to 2,000 bytes, longer refused with the reason); Wi-Fi set up with the ESP SoftAP Prov app as the Open Weapon Mount Computer, from Settings (the list's title); each message plays a hello, shows for 30 s, then the list; the last 64 kept in flash through restarts, the oldest dropped; Chinese and English in one pixel font; our own display code, no LVGL; built in four gates | [ADR-001](ADR-001-pager/README.md) |
| 002 | The idle clock, and a menu like OpenTrickler's | Built | Approved 2026-11-29, both gates built and proven on the unit 2026-11-29 (`menu`, `idle`, `gate3` pass); set up again from the Wi-Fi card by the owner (`setup` PASS). Built 2026-11-29 on the owner's word ("I like it"). Nothing left | Idle after 1 min (set in the menu): a seven-segment clock on the negative glass, the date and what waits under it, its brightness by the knob in ten steps; a click, Back or a message wakes it, a message at full brightness. A menu from the list's title in OpenTrickler's Helvetica and grid: Wi-Fi (ADR-001's Settings folded in), Idle after, About | [ADR-002](ADR-002-idle_and_menu/README.md) |
| 003 | Grey on the mini 12864: a driver, every screen on LVGL, and a figure that moves | Decided | Approved 2026-11-30, the ADR written and nothing built at the owner's word; gate 1 starts when the owner says so | A framebuffer driver as a component other projects import (`components/mini12864`: 8-bit grey, two buffers, 8 levels at 60 Hz by DMA, Bayer for motion and diffusion for stills, contrast and gamma calibrated, a portable core and a port for each chip), built to go back to OpenTrickler; LVGL 9.6.0 on every screen with OpenTrickler's menu system ported; Claude-chan animated in grey; three gates | [ADR-003](ADR-003-grey_driver/README.md) |
