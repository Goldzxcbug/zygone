# The menu: build spec

> [!NOTE]
> Written on 19 December 2026 by a design agent for variant B, "Monitor menu", which Ravindu picked on the design
> canvas. Built as written, with two changes: no camera margin (Zygone's glass starts below the camera already), and
> no turned-phone picture on the Rotate tab (it pushed the number aside; the number is centred as on Zoom).

Design canvas: https://claude.ai/artifact/Hi9B9me7wB7itWHzCnQPdr. Board "B. Monitor menu: live" can be played on the
phone: drag and tap the button, switch tabs, press the keys. Board "B. Monitor menu: every tab" shows each state.
Canvas source: `gen.py` and `canvas/project/` next to this file. The canvas draws 1 CSS px = 1u, so its numbers are
the ones below.

How it works: like a monitor's OSD. The floating button is the monitor's menu key. Tap it and a card opens next to
it, with a row of four labelled tabs (Rotate, Zoom, Pointer, Android) and one large stage that adjusts the chosen
tab. Tap the button again, or anywhere outside the card, to close it. The card is the same size on every tab, so
switching tabs or modes never moves anything.

## 1. Units and safe area

```
u = min(short_side / 360, long_side / 780)        short/long of the logical panel, in pixels
```

- In portrait this is today's `menu_u()`.
- **Landscape needs this change.** Today `menu_u(2340, 1080)` gives `min(6.5, 1.385) = 1.385`, so a 44u key is 61 px
  (about 4 mm) instead of 132 px. With the formula above a turned panel keeps the u it has upright, so a key is the
  same size under the finger at every turn. A landscape panel is then about 780u x 360u.
- Edge inset `E = 12u`. That is more than the 8u minimum because the S10's curved sides lose touches.
- Camera strip: keep `C = 36u` clear from the **physical** top edge of the glass. In portrait that is the logical top.
  At turn 90 or 270 it is the logical left or right edge. Use `C` in place of `E` on that edge.
- Sizes are in u. Colours are sRGB hex and an alpha from 0 to 1, stored premultiplied.

## 2. Colours

| Name | Hex | Alpha | Premultiplied RGBA | Used for |
|---|---|---|---|---|
| sheet | #000000 | 0.88 | 0,0,0,224 | card body |
| sheet-edge | #f2f2f2 | 0.12 | 29,29,29,31 | 1u hairline round the card |
| key | #262626 | 1 | 38,38,38,255 | keys, tabs, the segmented control's ground, the Android pill |
| key-pressed | #f2f2f2 | 1 | 242,242,242,255 | key under the finger |
| key-off | #262626 | 0.40 | 15,15,15,102 | key at its limit |
| ink | #f2f2f2 | 1 | | glyphs, values, labels |
| ink-dark | #000000 | 1 | | glyph and label on a selected tab, pressed key, selected segment |
| ink-off | #f2f2f2 | 0.25 | 61,61,61,64 | glyph on a key at its limit |
| label | #a8a8a8 | 1 | | tab labels (not selected), captions above values |
| label-dark | #262626 | 1 | | label on the selected tab |
| selected | #f2f2f2 | 1 | | selected tab, selected segment |
| track | #262626 | 1 | | value bar |
| fill | #bdbdbd | 1 | | value bar fill, mini-panel outline |
| button-body | #111111 | 0.78 | 13,13,13,199 | floating button, closed |
| button-edge | #f2f2f2 | 0.22 | 53,53,53,56 | its 1u hairline |
| button-held | #262626 | 0.92 | 35,35,35,235 | body while the finger is on it |
| button-held-edge | #f2f2f2 | 0.40 | 97,97,97,102 | hairline while held |
| button-open | #f2f2f2 | 1 | | body and hairline while the card is open; its dots turn #000000 |

These are the splash's greys with no accent. Over a white wallpaper the sheet is #1f1f1f at worst; #a8a8a8 on it is
about 7:1 and on #262626 about 6:1.

## 3. Floating button

| | |
|---|---|
| Size | 56u x 56u rounded square, corner radius 16u |
| Body | rounded rect 54u x 54u, radius 15u, inset 1u |
| Edge | the 1u ring between the 56u and the 54u rounded rect |
| Mark | three dots of diameter 6u at (14, 28), (28, 28), (42, 28) in button coordinates. These are the splash loader's three dots |
| Touch area | 72u x 72u centred on it (8u slop on each side), cut by the screen edge |
| Default place | right side, centre at y = H x 0.72 (thumb height). Today's handle is on the left; either works, pick one |
| Shown | whenever the guest is shown, also while the card is open |

States:

| State | Body | Edge | Dots |
|---|---|---|---|
| closed | button-body | button-edge | ink |
| idle (4 s after the last touch, card closed) | the closed look at 0.45 of its alpha | | |
| held or dragging | button-held | button-held-edge | ink |
| card open | button-open | button-open | #000000 |

For idle, either redraw with every alpha scaled or set the layer's alpha (`ASurfaceTransaction_setAlpha`, API 29)
and keep one buffer.

Touch:

- It is a tap until the finger has moved 8u from where it went down. Past that it is a drag, and the lift does not
  toggle the card. A shaky tap still counts as a tap; a deliberate push moves the button.
- A tap toggles the card. No long press, and no time limit on a tap.
- Starting a drag while the card is open closes the card.
- While dragging, the button's centre follows the finger at the offset where it was grabbed, clamped to
  x in [E + 28, W - E - 28] and y in [C + 28, H - E - 28] (C on the physical top edge, wherever that is).
- A drag only moves the layer: `panel->menu(panel, NULL, w, h, x, y)` moves it without a redraw (`overlay()` in
  `src/server/layer.c`).
- On lift it snaps to the nearer side: centre x = E + 28 if its centre is left of W / 2, else W - E - 28. y stays.
- Optional: animate the snap over 160 ms, ease-out on x and y. Without it, jump.
- Keep the side and y as a fraction of the y range, so a turn leaves the button on its side at the same height.

The button and the card are two buffers, so the menu needs a second layer, or one buffer covering both (it changes
size and place as the button moves). Two layers is simpler: the button's layer is drawn once per state and only moved.

## 4. The card

- **332u x 206u**, corner radius 22u, fill sheet, 1u ring sheet-edge. Padding 12u, so the inside is 308u x 182u.
- The same size on every tab and in every mode. Nothing inside changes place when a value changes.
- Coordinates below are card coordinates (origin at the card's top-left) unless a table says otherwise.

### Placement

Portrait: x = (W - 332) / 2 (14u on a 360u panel). Below the button if its centre is above the middle of the panel
(y = cy + 28 + 8), otherwise above it (y = cy - 28 - 8 - 206). Clamped to [C, H - E - 206].

Landscape: beside the button. Button on the right: x = button's left - 8 - 332. On the left: x = button's right + 8.
y = cy - 103, clamped to [E, H - E - 206] (C on the camera side).

### Tab row

Four tabs, **71u x 60u**, radius 14u, 8u apart, at y 12 to 72, x = 12 + i x 79 for i = 0..3.

| Tab | Glyph | Label |
|---|---|---|
| 0 | `rotate` | Rotate |
| 1 | `zoom` | Zoom |
| 2 | `pointer` | Pointer |
| 3 | `android` | Android |

Inside a tab (tab coordinates): glyph in a 22u box centred at (35.5, 20); label Cantarell 11u centred at (35.5, 44).
Not selected: tab key, glyph ink, label label. Selected: tab selected, glyph ink-dark, label label-dark.
The card reopens on the last tab used. The first time, Zoom.

Reserved: brightness becomes a fifth tab (`sun`, "Light"). Five tabs of 56u with 7u gaps fill the same 308u.

### Stage

The stage is 308u x 118u at card (12, 76). Coordinates in these tables are stage coordinates.

**Rotate**

| Part | Shape | Position | Look |
|---|---|---|---|
| turn left key | circle d 64u | centre (36, 59) | key, glyph `turn-left` in a 30u box |
| turn right key | circle d 64u | centre (272, 59) | key, glyph `turn-right` |
| caption | Cantarell 12u "Rotate" | centre (154, 35) | label |
| mini panel | 44u box | centre (118, 69) | glyph `mini-panel` turned to the current turn |
| value | Cantarell 40u, "0", "90", "180", "270" and a degree sign | centre (182, 69), room 80u | ink |

**Zoom**

| Part | Shape | Position | Look |
|---|---|---|---|
| smaller key | circle d 64u | centre (36, 59) | key, glyph `minus` 30u |
| larger key | circle d 64u | centre (272, 59) | key, glyph `plus` 30u |
| caption | Cantarell 12u "Zoom" | centre (154, 30) | label |
| value | Cantarell 40u, "125%" | centre (154, 64), room 140u | ink |
| bar | capsule 120u x 3u, x 94 to 214 | centre y 95 | track; fill from the left, length 120 x (zoom - 50) / 250 |

**Pointer** (touch mode and pointer speed in one place)

| Part | Shape | Position | Look |
|---|---|---|---|
| segmented ground | pill 264u x 44u | x 22 to 286, y 4 to 48 | key |
| "Touchscreen" segment | pill 128u x 36u | centre (90, 26) | selected when touch mode is direct |
| "Touchpad" segment | pill 128u x 36u | centre (218, 26) | selected when touchpad mode is on |
| segment labels | Cantarell 14u | centred in each segment | ink-dark on the selected one, ink on the other |
| slower key | circle d 44u | centre (30, 84) | key, glyph `minus` 24u |
| faster key | circle d 44u | centre (278, 84) | key, glyph `plus` 24u |
| caption | Cantarell 11u | centre (154, 67) | label. "Mouse speed" in Touchscreen mode, "Touchpad speed" in Touchpad mode |
| value | Cantarell 20u, "150%" | centre (154, 86), room 140u | ink |
| bar | capsule 144u x 3u, x 82 to 226 | centre y 106 | track; fill 144 x ln(speed / 10) / ln(100), so each x1.25 step moves it the same distance |

The speed row stays live in both modes because `pointer.speed` moves the pointer for a real mouse
(`src/server/seat.c:302`) as well as in touchpad mode (`src/server/touchpad.c:40`). Switching modes changes two
fills and one caption and nothing else, so nothing on the stage moves. Tapping the segment that is already selected
does nothing.

**Android**

| Part | Shape | Position | Look |
|---|---|---|---|
| leave pill | pill 240u x 64u | centre (154, 59) | key; pressed key-pressed with ink-dark |
| glyph | `android` in a 30u box | centre (86, 59) | ink |
| label | Cantarell 17u "Back to Android" | centre (175, 59), room 130u | ink |

Leaving takes two taps (the tab, then the pill), so a stray tap on the card cannot leave by accident.

## 5. States and touch

| State | Look | Touch |
|---|---|---|
| normal | key + ink | acts on lift if the finger lifts on the same target it went down on, as `menu_finger()` does now |
| pressed | key-pressed + ink-dark | while the finger is on it |
| at limit | key-off + ink-off. Zoom smaller at 50, larger at 300; speed slower at 10, faster at 1000 | does nothing and does not close the card |
| tab tap | selects that tab and redraws the card | |
| outside | | a tap that goes down and lifts outside the card and the button closes the card, as today |

Values redraw from what comes back through `server_resized()` and the others, as now. A tab change only redraws the
card buffer (332u x 206u).

Optional animation: card open from alpha 0 to 1 in 120 ms. Close: none. Tab change: none (an instant swap is what
keeps it from looking jumpy).

## 6. Glyphs

All on a 24u box, origin top-left, y down (the same as the canvas's SVG). Scale by box / 24. Round caps on every
stroke, which also round the joins. Stroke 2u for `plus`, `minus`, `turn-*`; 1.75u for the others, at a 24u box,
scaled with it.

| Name | Construction |
|---|---|
| `plus` | segments (5,12)-(19,12) and (12,5)-(12,19) |
| `minus` | segment (5,12)-(19,12) |
| `turn-right` | arc: centre (12,12), radius 7, from (16.95,7.05) clockwise 315 degrees to (12,5). Head: segments (14,5)-(10.5,1.5) and (14,5)-(10.5,8.5) |
| `turn-left` | `turn-right` mirrored about x = 12 |
| `rotate` (tab) | a phone turning: arc centre (12,12), radius 8, from (18.93,8) clockwise 300 degrees to (12,4); head (14,4)-(11,1) and (14,4)-(11,7); inside it a rounded-rect outline x 9..15, y 7.5..16.5, radius 1.5, stroke 1.5 |
| `zoom` (tab) | a magnifier with a plus: ring centre (10.5,10.5) radius 6.5; handle (15.5,15.5)-(20,20); plus (8,10.5)-(13,10.5) and (10.5,8)-(10.5,13) |
| `pointer` (tab) | the arrow cursor: closed path (7,4)-(7,19)-(11,15)-(17,15)-(7,4) |
| `android` (tab and pill) | Android's robot head. Filled half disc: centre (12,17.5), radius 9, the top half. Eyes: circles of radius 1.15 at (8.6,14.1) and (15.4,14.1), drawn after the disc in the colour under the glyph (they are holes). Antennae: segments (7.4,10.7)-(5.1,7.4) and (16.6,10.7)-(18.9,7.4), stroke 1.5 |
| `sun` (reserved tab) | ring centre (12,12) radius 3.5; eight rays from radius 6 to 8.5 at every 45 degrees |
| `mini-panel` | rounded-rect outline x 7..17, y 2..22, radius 2.5, stroke 1.5, fill colour; segment (10,5)-(14,5), stroke 2, ink. The whole glyph turned by the current turn about (12,12): at 90 it lies on its side with the bar on the right |

The Android head is Google's robot, redrawn. Google's brand page allows it to be reproduced or modified under
CC BY 3.0 with this line: "The Android robot is reproduced or modified from work created and shared by Google and
used according to terms described in the Creative Commons 3.0 Attribution License." Put that line in the README or a
NOTICE file and in a comment above the glyph. Draw it in the card's greys, not Android green. Source:
https://developer.android.com/distribute/marketing-tools/brand-guidelines (read 19 Dec 2026).

No icon set is used. Text is Cantarell (OFL), already in the tree.

## 7. What the primitives need

`splash.c` has a horizontal capsule, text and coverage masks. On top of that this needs:

1. **A segment at any angle with round caps** (a sample's distance to the segment, under half the stroke). Most glyphs
   are made of these.
2. **An arc band**: a ring sector, sampled as `r_in <= d <= r_out` and the angle inside the sweep, with a round cap
   at each end. `turn-left`, `turn-right` and `rotate` use it.
3. **A half disc** (a circle sample with `y <= cy`) for the Android head.
4. **Rounded rect, filled and as an outline** (outline = outer coverage minus inner).
5. **Alpha.** `mix()` blends the colour bytes and leaves alpha alone, and `menu.c` then makes every pixel opaque.
   Translucency needs a premultiplied "over" that writes alpha too. The layer is already set `TRANSLUCENT`.
6. **The degree sign.** `cantarell.h` holds ' ' to '~' only. Add U+00B0 to `scripts/splash-font.py`'s set, or draw a
   ring of outer diameter 4.5u x (40/17), stroke 1.25u x (40/17), right of the last digit at the digits' top.
7. **A second menu layer** for the button, or one buffer for both (see section 3).

Everything else (circles, pills) the 4 x 4 sampling in `capsule()` already does.
