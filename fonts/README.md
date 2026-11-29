# The screen's fonts

BDF bitmap fonts. `tools/ui_mock` draws the mock-ups with them, and the firmware's font is made from the same files at build time (ADR-001), so a mock-up shows what the unit draws.

| File | Used for |
|---|---|
| `fusion-pixel-12px-proportional-zh_hans.bdf` | What a message says: Chinese and Latin in one face (38,214 glyphs, 19,546 of them CJK unified ideographs) |
| `fusion-pixel-10px-proportional-zh_hans.bdf` | The title band and small words (25,919 glyphs, 10,687 CJK unified: a rare character in a sender's name may show as a box here) |
| `claude_chan.txt` | The hello's figure: four poses of 48 x 48 stacked (ahead, left, right, blink), '#' a lit pixel |
| `helvR14.bdf` | The mock-up sheet's captions only; not in the firmware |
| `helvR08.bdf`, `helvB08.bdf` | OpenTrickler's faces: the menu's text and titles, and the line under the idle clock (ADR-002); a character they lack is drawn from Fusion Pixel 10 px |
| `helvB18.bdf` | OpenTrickler's figure face, kept for comparison (the idle clock's digits were drawn instead, ADR-002); not in the firmware |

## Where they come from

- **Fusion Pixel Font** by TakWolf, release 2026.11.10 (github.com/TakWolf/fusion-pixel-font), the zh_Hans BDF files of the 12 px and 10 px proportional sets, copied unchanged. SIL Open Font License 1.1; it is built from Ark Pixel Font, Cubic 11, Galmuri and Boutique Bitmap 9x9, whose licences are in `fusion-pixel-licenses/`.
- **`claude_chan.txt`** was drawn for the OpenTrickler firmware (its ADR-010, 2026-11-18) and copied unchanged.
- **The Helvetica BDF files** are Adobe's and Digital's X11 Helvetica, with Markus Kuhn's ISO 10646 extension, as u8g2 carries them, copied from the OpenTrickler firmware's `fonts/`.

## The Helvetica files' notice

Every Helvetica BDF file carries it in its `COMMENT` lines:

> Copyright 1984-1989, 1994 Adobe Systems Incorporated.
> Copyright 1988, 1994 Digital Equipment Corporation.
>
> Adobe is a trademark of Adobe Systems Incorporated which may be registered in certain jurisdictions. Permission to use these trademarks is hereby granted only in association with the images described in this file.
>
> Permission to use, copy, modify, distribute and sell this software and its documentation for any purpose and without fee is hereby granted, provided that the above copyright notices appear in all copies and that both those copyright notices and this permission notice appear in supporting documentation, and that the names of Adobe Systems and Digital Equipment Corporation not be used in advertising or publicity pertaining to distribution of the software without specific, written prior permission. Adobe Systems and Digital Equipment Corporation make no representations about the suitability of this software for any purpose. It is provided "as is" without express or implied warranty.
