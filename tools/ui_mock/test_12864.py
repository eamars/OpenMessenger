"""
Gate 1's test screen (ADR-001), drawn as main/ui/ui.c draws it, so a snap of the unit compares with it pixel for
pixel (tools/remote_control/rc_run.py gate1).

    venv\\Scripts\\python tools\\ui_mock\\test_12864.py [--out <folder>]

writes a sheet of a few states. What the screen shows:
- the panel's edge, every outer pixel lit: a column or row lost at an edge shows;
- a triangle in the top left corner: the picture's way up;
- a square for each click, then each Back, since the start (nine, then they start again);
- a mark on a track at the bottom, a step a detent (fifteen steps, then it starts again);
- Claude-chan at the right: she blinks after a click, otherwise she looks ahead, left, right as the knob turns.
"""
import argparse
import sys
from pathlib import Path

from panel import Font, Panel, REPO, W, H, write_sheet

POSES = (REPO / "fonts" / "claude_chan.txt").read_text().split()
AHEAD, LEFT, RIGHT, BLINK = 0, 1, 2, 3
DEFAULT_OUT = REPO / "docs" / "developments_plans" / "ADR-001-pager" / "mockups"


def test_screen(turns=0, clicks=0, backs=0, last=None):
    """
    The test screen for a state.

    Args:
        turns: clockwise detents less counter-clockwise ones.
        clicks: clicks since the start.
        backs: Backs since the start.
        last: the last event ("cw", "ccw", "click", "back"), or None before the first.

    Returns:
        The Panel.
    """
    p = Panel()
    p.frame(0, 0, W, H)
    for i in range(6):
        p.rect(2, 2 + i, 6 - i, 1)
    for i in range(clicks % 9):
        p.rect(12 + i * 5, 3, 3, 3)
    for i in range(backs % 9):
        p.rect(12 + i * 5, 9, 3, 3)
    p.rect(4, 58, 60, 1)
    p.rect(4 + (turns % 15) * 4, 55, 3, 7)
    pose = (AHEAD, LEFT, RIGHT)[turns % 3]
    if last == "click":
        pose = BLINK
    p.icon(W - 48 - 2, 14, POSES[pose * 48:(pose + 1) * 48])
    return p


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args()
    states = [
        ((0, 0, 0, None), "At the start"),
        ((1, 0, 0, "cw"), "A detent clockwise"),
        ((-2, 0, 0, "ccw"), "Three back: -2"),
        ((-2, 3, 0, "click"), "Three clicks: she blinks"),
        ((-2, 3, 2, "back"), "Two Backs"),
    ]
    panels = [test_screen(*state) for state, _ in states]
    sheet = args.out / "gate1_test_12864.png"
    write_sheet(sheet, panels, [caption for _, caption in states], Font.bdf("helvR14"), scale=3, columns=5, bright=True)
    print(sheet)
    return 0


if __name__ == "__main__":
    sys.exit(main())
