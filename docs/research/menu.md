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

---

# Part 2: five tabs and the edge handle

> [!NOTE]
> Written the same day by a second design agent, and built as written. It replaces the floating button of
> part 1 with a handle on the edge, and splits the Pointer tab into Touch and Speed.

Design canvas: https://claude.ai/artifact/Hi9B9me7wB7itWHzCnQPdr, section "B2" below the old variants. Board
"B2. Edge handle: live" can be played on the phone: tap the bar, swipe in from it, or hold it and drag. "B2. Five
tabs" shows every tab, "B2. Edge handle: measurements" has the numbers at 4 px per u, and the portrait and
landscape boards show each state. Canvas source: `gen.py` and `canvas/project/` next to this file (the B2 section of
`gen.py`). 1 CSS px = 1u on the canvas, so its numbers are the ones below.

This changes two things in the built menu (`src/server/menu.c`, `menu.h`, spec `docs/research/menu.md`) and keeps
everything else: the card's size, colours, keys, the Rotate, Zoom and Android stages, act-on-lift, tap outside to
close.

1. The Pointer tab is split in two. **Touch** picks Touchscreen or Touchpad. **Speed** is the Zoom stage for pointer
   speed. Five tabs: Rotate, Zoom, Touch, Speed, Android.
2. The floating 40u button is replaced by an **edge handle**: a thin bar on the side of the glass with a wider,
   taller touch zone behind it. Tap it or swipe in from it to open the card; hold it to move it.

## 1. Units

Unchanged: `u = min(short_side / 360, long_side / 780)`, `E = 12u`. No camera margin: Zygone's glass starts below
the camera already (as built). `d` below is the distance inward from the glass edge the handle sits on, in u.

New constants (u unless said):

| Name | Value | What |
|---|---|---|
| `BAR_D`, `BAR_W`, `BAR_H` | 4, 6, 64 | the bar: from d 4 to d 10, 64 tall |
| `ZONE_D`, `ZONE_H` | 32, 88 | the touch zone: d 0 to 32, 44 above and below the handle's middle |
| `GRIP_W`, `GRIP_H` | 16, 72 | the handle while it is being moved |
| `CORNER` | 40 | the zone keeps this far from the top and bottom glass edges |
| `CARD_IN` | 14 | the card's side from the handle's glass edge (landscape) |
| `SLOP` | 8 | today's `MENU_DRAG`: inside it a finger has not moved |
| `SWIPE` | 16 | inward travel that opens the card |
| `HOLD_MS` | 500 | still this long: the handle can be moved |

`MENU_BUTTON`, `MENU_BUTTON_REACH` and `MENU_GAP` go.

## 2. Colours

All from part 1. New uses:

| Name | Hex | Alpha | Premultiplied RGBA | Used for |
|---|---|---|---|---|
| handle-ground | #111111 | 0.55 | 9,9,9,140 | the bar's body, closed |
| handle-core | #f2f2f2 | 0.85 | 205,205,205,217 | the light line inside it |
| button-held | #262626 | 0.92 | 35,35,35,235 | bar body while a finger is on it; the grip's body |
| button-held-edge | #f2f2f2 | 0.40 | 97,97,97,102 | the grip's 1u ring |
| ink | #f2f2f2 | 1 | | core while held, grip lines, bar body while the card is open |
| ink-dark | #000000 | 1 | | core while the card is open |
| tile-pressed | #8c8c8c | 1 | | a Touch tile under the finger that is not chosen. Opaque on purpose: see the `touchscreen` glyph |

The two-tone bar (dark body, light line) is what keeps it visible on a white wallpaper and on a black one.

## 3. Tab row, five tabs

Five tabs, **56u x 60u**, radius 14u, 7u apart, at y 12 to 72, `x = 12 + i x 63` for i = 0..4. 5 x 56 + 4 x 7 = 308.

| i | Tab | Glyph | Label | Was |
|---|---|---|---|---|
| 0 | `MENU_ROTATE` | `rotate` | Rotate | |
| 1 | `MENU_ZOOM` | `zoom` | Zoom | |
| 2 | `MENU_TOUCH` | `touch` | Touch | half of Pointer |
| 3 | `MENU_SPEED` | `speed` | Speed | the other half |
| 4 | `MENU_ANDROID` | `android` | Android | |

Inside a tab (tab coordinates): glyph in a 22u box with its top left at (17, 9), so centred at (28, 20); label
Cantarell 11u centred at (28, 44), room 52u. Colours as part 1. First open: Zoom; then the last tab used.

### The sixth tab (brightness, later)

**Android stays a tab, the last one.** Six tabs of **48u x 60u, 4u apart**, `x = 12 + i x 52` (6 x 48 + 5 x 4 = 308),
glyph centred at (24, 20), label room 44u. "Android" at 11u is about 40u wide, so it fits. Order: Rotate, Zoom,
Touch, Speed, Light, Android.

Why it stays: a tab tap only changes the stage, so a narrower tab or a tighter gap can cost a wrong tab but never a
wrong action; leaving still takes the tab and then the pill. Moving Android anywhere else (a corner key, a gesture on
the handle) adds a second kind of control for one action, and a gesture would be found by accident. If a seventh
setting ever comes, that is the point to move it, not before.

## 4. Stages

The stage is 308u x 118u at card (12, 76), as before. Stage coordinates below.

**One grid.** Every round key is 64u across with its middle at (36, 59) or (272, 59), on Rotate, Zoom and Speed.
The Touch tiles and the Android pill are centred on the same line, y = 59. The Touch tiles span exactly from the
left key's outer edge to the right key's (x 4 to 304). A value is Cantarell 40u at (154, 64) under a 12u caption at
(154, 30) on every stage that has one.

**Rotate, Zoom, Android**: as built.

**Touch**

| Part | Shape | Position | Look |
|---|---|---|---|
| Touchscreen tile | rounded rect 146u x 88u, radius 18u | x 4 to 150, y 15 to 103 | chosen: selected, otherwise key |
| Touchpad tile | the same | x 158 to 304, y 15 to 103 | chosen when touchpad mode is on |
| icon | `touchscreen` / `touchpad` in a 28u box | top left at tile (59, 13), centred at tile (73, 27) | ink, ink-dark on the chosen one |
| name | Cantarell 15u "Touchscreen" / "Touchpad" | centred at tile (73, 56), room 130u | ink, ink-dark on the chosen one |
| what it does | Cantarell 11u "Tap what you see" / "Move a pointer" | centred at tile (73, 74), room 130u | label, label-dark on the chosen one |

- Targets are the tile rectangles (`TOUCHSCREEN`, `TOUCHPAD`, as today). No slop around them: the gap between them is
  8u and a tile is far bigger than a finger.
- Under the finger and not chosen: ground tile-pressed, ink-dark. The chosen tile does not change under a finger,
  and tapping it does nothing (as today).
- A tap on the other tile asks `CONTROL_TOUCHPAD` on lift, the same `act()` branch as today. Switching redraws two
  tiles and nothing moves.

**Speed** (the Zoom stage, for `pointer.speed`)

| Part | Shape | Position | Look |
|---|---|---|---|
| slower key | circle d 64u | centre (36, 59) | key, glyph `minus` 30u; key-off below 10% |
| faster key | circle d 64u | centre (272, 59) | key, glyph `plus` 30u; key-off above 1000% |
| caption | Cantarell 12u | centre (154, 30) | label. "Mouse speed" in Touchscreen mode, "Touchpad speed" in Touchpad mode |
| value | Cantarell 40u, "150%" | centre (154, 64), room 140u | ink |
| bar | capsule 120u x 3u, x 94 to 214 | centre y 95 | track; fill 120 x ln(speed / 10) / ln(100) |

Steps and limits as today (`x 4/5`, `x 5/4`, `MOUSE_LEAST` 10, `MOUSE_MOST` 1000). Key hit radius as Zoom (32 + 4).
"1000%" at 40u is about 125u, inside the 140u room.

In code: `enum menu_tab { MENU_ROTATE, MENU_ZOOM, MENU_TOUCH, MENU_SPEED, MENU_ANDROID, MENU_TABS }`,
`menu_tab_x(i) = 12 + i * 63`, `MENU_TAB_W 56`. `card_target()` and `act()` lose the Pointer branch: Touch returns
`TOUCHSCREEN`/`TOUCHPAD` from the tile rectangles, Speed goes through the `MENU_ROTATE || MENU_ZOOM` key test and
the old speed branch of `act()` moves under `MENU_SPEED`.

## 5. The edge handle

### Look

The handle's layer is **16u x 80u**, one buffer, redrawn per state and otherwise only moved. At rest its outer side
lies on the glass edge (`x = W - 16u` on the right, 0 on the left) and its middle on the handle's height `hy`
(`y = hy - 40u`). Drawn inside it, for the right edge (mirror for the left):

| State | Bar (capsule, radius = half its width) | Core (capsule, centred in the bar) | Layer |
|---|---|---|---|
| rest | 6u x 64u, d 4 to 10, handle-ground | 2u x 52u, handle-core | |
| idle (4 s untouched, card closed) | as rest | as rest | 0.45 of every alpha (`IDLE_FADE`, as today) |
| held (finger down, not yet anything else) | **10u x 80u**, d 3 to 13, button-held | 3u x 68u, ink | |
| open (card open) | 6u x 64u, d 4 to 10, ink | 2u x 52u, ink-dark | |
| armed and moving | not drawn | | the grip, below |

Held grows past a fingertip (a fingertip is about 50u on the S10), so the light ends show above and below the finger
and the person sees the hit at once, which the old pill never showed.

**Grip** (armed, and while moving): rounded rect 16u x 72u, radius 8u, centred in the layer's width and on `hy`;
body button-held, 1u ring button-held-edge (frame between the 16 x 72 and the 14 x 70, radius 8 and 7); three
segments 6u long, stroke 1.5u, ink, at x 5 to 11 (layer coordinates) and y = middle - 6, middle, middle + 6. It
says "this can be moved" and looks like the old button's held state.

Default place: right edge, `place = 720` (today's `MENU_RIGHT` and `MENU_PLACE`).

```
hy = CORNER + ZONE_H / 2 + (H - 2 x CORNER - ZONE_H) x place / 1000      that is 84u to H - 84u
```

Portrait (H = 780u): 84 to 696, default 525. Landscape (H = 360u): 84 to 276, default 222. The zone then never
reaches into the glass's rounded corners or the top and bottom 40u, where a curved panel is least reliable.
`CONTROL_BUTTON` keeps its encoding (place, + 1000 for the right side), so a saved place survives the change and a
turn keeps the side and the height.

### Touch zone

```
right edge:  W - 32u <= x <= W        and   |y - hy| <= 44u
left edge:   0 <= x <= 32u            and   |y - hy| <= 44u
```

32u is 6 mm on the S10 (u is about 0.18 mm there): past the curve, where touches register reliably, and wide
enough to catch a finger aimed at the bar that the panel reports a few units inward. When the raw edge recording
says how far inward edge touches land, set `ZONE_D` to that offset + 16u (a fingertip's half width), and not below
24u.

Hit order in `menu_wants()`:

1. Card open: only the card counts. Anything that is not on the card, the handle included, is "outside" and closes
   the card on lift, as today. (In portrait the card covers d 14 to 32 of the zone, so this also keeps the right
   key's 36u reach whole.)
2. Card closed: the zone. A finger that goes down in it belongs to the menu until it lifts, as the button's did.
3. Otherwise the guest.

### Gestures

Measured from where the finger went down, in u, with `in` = travel toward the middle of the glass (`-dx` on the
right edge, `dx` on the left) and `dy` the travel along the edge.

| Phase | Event | Result |
|---|---|---|
| (down in the zone) | | **pressed**: draw held, start the `HOLD_MS` timer |
| pressed | lift, moved <= `SLOP` | **tap**: open the card (it was closed, see hit order) |
| pressed | `in >= SWIPE` and `in >= 1.5 x abs(dy)` | **swipe**: open the card **now**, not on lift; draw open; the rest of the touch is ignored |
| pressed | moved > `SLOP` any other way (along the edge, outward) | **cancelled**: draw rest; the rest of the touch is ignored, nothing on lift |
| pressed | timer fires, moved <= `SLOP` | **armed**: draw the grip in place |
| armed | moved > `SLOP` from where it was armed | **moving**: the grip's middle follows the finger at the grab offset, clamped to x in [E + 8, W - E - 8] and y in [84, H - 84]. Move the layer only (`panel->button(panel, NULL, ...)`) |
| armed | lift without moving | **nothing**: draw rest. This is what keeps a palm or a grip on the edge from opening anything |
| moving | lift | side = left if the grip's middle is left of W / 2, else right; `hy` = the grip's y; save with `CONTROL_BUTTON`; draw rest at the new place |

- The timer is a `wl_event_loop_add_timer` like the idle one; the long press needs it because a still finger sends
  no events. Cancel it on lift and on cancel.
- Tap and swipe only open. Closing is a tap outside the card (the handle counts as outside), as today.
- Optional, only if it is cheap: on lift after moving, slide to the edge over 160 ms, ease-out. Without it, jump.
- Optional: open the card with a 120 ms fade, as part 1 says. No slide: a moving card is slower to read.

Why a swipe opens at the threshold: the swipe is the deliberate gesture, and opening while the finger still travels
is what makes it feel like Samsung's edge panel instead of a button that waits for a lift.

What it costs: a touch that starts in the 32u x 88u zone never reaches the guest, so a window's scroll bar under it
cannot be dragged there. The zone is small and the handle can be moved; a scroll that starts there is cancelled and
does nothing, it does not move the handle.

### Where the card opens

```
portrait  (W <= H):  x = (W - 332u) / 2
landscape (W > H):   x = W - CARD_IN - 332u  with the handle on the right,  CARD_IN  on the left
both:                y = hy - 103u, clamped to [E, H - E - 206u]
```

The card's middle is on the handle's height, so it reads as coming out of it; near the top or bottom the clamp holds
it 12u from the glass and the handle stays where it is. In landscape the card sits 14u from the handle's edge, beside
the bar, with the zone behind its first 18u. That is the same 14u a centred card has on a 360u portrait panel.

`menu_card_at()` keeps its shape: replace `off = (MENU_BUTTON / 2 + MENU_GAP) * u` and the above/below choice with
the two lines above.

## 6. Glyphs

24u box, round caps, stroke 1.75u unless said, as part 1. A rounded-rect outline "x a..b, y c..d, radius r" is drawn
as `draw_round_frame` with the outer rect grown by half the stroke and radius r + stroke / 2, as `ROTATE` does now.
`draw_arc(cx, cy, r, start, sweep)` angles: 0 is +x, positive turns clockwise on screen (y down).

| Name | Construction |
|---|---|
| `touch` (tab) | a fingertip with two ripples. Finger: segments (9,22)-(9,13) and (15,22)-(15,13), arc centre (12,13) r 3, start 180, sweep 180. Ripples: arc centre (12,13) r 6.5, start -150, sweep 120; arc centre (12,13) r 10, start -140, sweep 100 |
| `speed` (tab) | a gauge. Arc centre (12,14) r 8, start 150, sweep 240. Needle segment (12,14)-(16.5,9.5). Hub: filled circle centre (12,14) r 1.75 |
| `touchscreen` (tile) | a phone with a finger on it. Rounded-rect outline x 3..15, y 2..20, radius 2.5. Then a knock-out: segment (14.5,23.5)-(14.5,13), width 8.5, in the **tile's ground colour** (it hides the phone's corner under the finger, as the Android eyes are holes). Then the finger: segments (12,23)-(12,13) and (17,23)-(17,13), arc centre (14.5,13) r 2.5, start 180, sweep 180. Ripple: arc centre (14.5,11.2) r 5, start -160, sweep 140 |
| `touchpad` (tile) | a laptop touchpad. Rounded-rect outline x 3..21, y 5..19, radius 2.5. Segments (3,15)-(21,15) and (12,15)-(12,19) |
| `grip` | see section 5: three 6u segments, stroke 1.5u |

The knock-out only works over an opaque ground, which is why a pressed Touch tile is the opaque tile-pressed and not
part 1's `INK` at 0.6.

## 7. What the code needs

Nothing new in `draw.c`: capsules are `draw_round_rect` with radius w / 2, the rest is segments, arcs, circles and
frames that exist. In `menu.c` and `menu.h`:

1. Tabs and stages, section 4.
2. `BUTTON` target becomes the handle; `menu_wants()` tests the zone (section 5), card first when open.
3. `button_finger()` becomes the phase table above. New state: `phase` (pressed, armed, moving, done) and a
   `hold_timer` next to `idle_timer`, destroyed in `menu_destroy()`.
4. `draw_button()` draws the 16u x 80u layer per state; `put_button()` places it on the edge, or centred on the
   finger while moving.
5. `menu_button_at()` returns the bar's middle: `x = W - 7u` (or `7u` on the left), `y = hy` from the formula above.
   `menu_card_at()`: the formulas above. `tests/scaled.c` taps through both (lines 625 to 637, fine as they are) and
   also builds the left button's middle by hand from `MENU_EDGE + MENU_BUTTON / 2` (line 651): that line becomes
   `menu_button_at(..., 0, place, ...)`.

## 8. Not decided here

- The zone's width, 32u, is a guess for the S10's curve until the raw edge recording shows where edge touches land.
- A second finger landing while one is in the zone (a palm and a thumb) could cancel the handle. Left out: the
  seat hands fingers to the menu one at a time and has no hook for it, and "hold then lift does nothing" already
  covers a still palm.

---

# Part 3: More, a small settings list

> [!NOTE]
> Written on 19 December 2026 by the same design agent, from Ravindu's own sketch, and built as written, except:
> scrolling (section 6) waits for a fourth row, as the spec allows, so `draw_picture()` is not in `draw.c`; and
> before the screen process has read the brightness, its value reads "-" with both keys off. Part 2's Android tab
> is gone: its button is the list's Return. Its first two attempts, a second tab row and a taller More card, are in
> the canvas's history.

Design canvas: https://claude.ai/artifact/Hi9B9me7wB7itWHzCnQPdr. Section "B5" is at the top:

- "B5. More as a list: live" can be played. Tap the bar on the right, then More, and drag the list. The Tweaks turn
  the placeholder rows off and take the cutout away.
- "Every state" shows the other tabs at the new size.
- "Rows and hit zones" is drawn at 2x, with the touch areas dashed.
- "Landscape" shows turn 90/270.

Canvas source: the B5 section of `gen.py` next to this file. 1 CSS px = 1u.

This is the pick, from Ravindu's sketch. It replaces SPEC-3 and SPEC-4. Built on what is in the tree:
`src/server/menu.c`, `menu.h`, `draw.c`. Everything not named here stays as built: the edge handle, the colours, the
Rotate, Zoom, Touch and Speed stages, act-on-lift, a tap outside closes.

## 1. The card: 332u x 232u, on every tab

- **Width stays 332u.** The rows fit in the 308u inside with room to spare: the widest, "Use the camera area" and its
  switch, leaves about 80u of air. A portrait panel has 360u, so 336u is the most it could ever be.
- **Height grows from 206u to 232u, on every tab**, so that three rows of 48u fit under the tabs:
  `12 + 60 + 4 + 3 x 48 + 12 = 232`. The card is the same size on every tab, so switching tabs moves nothing.
- **Landscape fits**: 232u of the 336u there is (360u less 12u at each end).

In `menu.h`:

```c
#define MENU_CARD_H 232   /* was 206 */
#define MENU_STAGE_Y 89   /* was 76: the 118u stages, centred in the 144u under the tabs */
```

Rotate, Zoom, Touch and Speed draw exactly as now, 13u lower: their coordinates are all from `MENU_STAGE_Y`.
`menu_card_at()` already uses `MENU_CARD_H`, so it places the taller card as it is (`y = hy - 116u`, clamped
12u from the glass).

If 26u more is too much: the rows could be 40u and the card stay 206u. That puts the rows under Android's 48dp
touch height on some phones (40u is about 7 to 8 mm), so I did not take it.

## 2. The tab row

As built. Slot 4, Android's place, becomes **More**: glyph `sliders`, label "More". It is an ordinary tab: chosen,
it is drawn as a chosen tab, and the card reopens on it if it was the last one used.

## 3. Type, colours, grid

**Type** (Cantarell regular, the 48 px masks; at 3 to 4 px per u, 14u is about the masks' own size, so it stays
sharp):

| Size | Used for | Colour |
|---|---|---|
| 11u | tab labels | LABEL, KEY on the chosen tab (as built) |
| 12u | the Return button's word | INK, #000000 pressed |
| 14u | row labels, the brightness value | INK |

Nothing on this tab is larger than 14u: no big value glyphs.

**Colours**: the ones in `menu.c`, plus:

| Name | Hex | Alpha | Premultiplied RGBA | Used for |
|---|---|---|---|---|
| divider | #f2f2f2 | 0.12 | 29,29,29,31 | hairlines (the sheet edge's colour) |
| return-edge | #f2f2f2 | 0.40 | 96,96,96,102 | the Return button's 1u line |
| row-pressed | #262626 | 0.60 | 22,22,22,153 | the Camera row under a finger |
| thumb | #f2f2f2 | 0.30 | 73,73,73,77 | the scroll bar |

**Grid** (row coordinates, origin at the row's top left; every number a multiple of 4 except the controls'
own sizes):

| Column | x | What |
|---|---|---|
| icon | 12 to 32 | a 20u glyph box, LABEL grey, centred on y 24 |
| label | from 44 | 14u, INK, left-aligned, centred on y 24 |
| controls | end at 296 | 12u from the right, as the icon is 12u from the left |

Left-aligned text: `draw_text(cx = x + min(draw_text_width(14u, s), room) / 2, ...)`.

## 4. The list

| Part | Card coordinates | |
|---|---|---|
| window | x 12 to 320, y 76 to 220: **308u x 144u** | the list is drawn only inside it |
| top line | x 12 to 320, y 76, 1u | divider |
| scroll bar | x 323 to 326 | only when the list is longer than the window (section 6) |

Row `i` (from 0) lies at list y `48 x i` to `48 x i + 48`. Between two rows, a 1u divider at the lower row's top,
from row x 44 to 296: under the labels, not under the icons, as phone settings lists do.

### Brightness (row 0)

| Part | Shape | Row coordinates | Look |
|---|---|---|---|
| icon | `sun`, 20u box | top left (12, 14) | LABEL |
| label | "Brightness" | from x 44, y 24 | 14u INK |
| dimmer key | circle d 28u, glyph `minus` in a 14u box | centre (194, 24) | KEY + INK; pressed INK + #000000; off at 10% (KEY 0.40, INK 0.25) |
| value | "60%", centred | centre (238, 24), room 40u | 14u INK |
| brighter key | circle d 28u, glyph `plus` in a 14u box | centre (282, 24) | as the dimmer; off at 100% |

Hit zones: **44u x 48u** round each key, x 172 to 216 and x 260 to 304, the row's full height. Between them the
value (x 218 to 258) is not a target, so the two never touch.

Steps of 10 on the tens, from 10 to 100 (10 is the floor, so the menu cannot black the panel out):

```
brighter:  min(100, floor(p / 10) x 10 + 10)        dimmer:  max(10, ceil(p / 10) x 10 - 10)
```

### Camera (row 1)

| Part | Shape | Row coordinates | Look |
|---|---|---|---|
| icon | `notch`, 20u box | top left (12, 14) | LABEL |
| label | "Use the camera area" | from x 44, y 24 | 14u INK |
| switch track | rounded rect 40u x 24u, radius 12u | x 256 to 296, y 12 to 36 | off: KEY. On: INK |
| switch knob | circle d 18u | centre (268, 24) off, (284, 24) on | off: LABEL. On: #000000 |
| pressed | rounded rect 308u x 48u, radius 10u, under the rest | the whole row | row-pressed |

- **Hit zone: the whole row**, 308u x 48u. A tap flips it.
- On means the guest gets the whole panel, under the camera too (`cutout` 1). Off keeps it below the camera, as
  today (`cutout` 0).
- **No cutout on this phone** (`screen->top` is 0): the label reads "No camera cutout" in LABEL, track KEY 0.40,
  knob INK 0.25. The row is not a target.

### Android (row 2)

| Part | Shape | Row coordinates | Look |
|---|---|---|---|
| icon | `android`, 20u box | top left (12, 14) | LABEL; its eyes are holes, drawn in the sheet's colour (#000000 at 0.88) |
| label | "Android" | from x 44, y 24 | 14u INK |
| Return button | rounded rect 72u x 28u, radius 14u, 1u line | x 224 to 296, y 10 to 38 | line return-edge, no fill; pressed: filled INK, line INK |
| its word | "Return" | centre (260, 24), room 60u | 12u INK; pressed #000000 |

Hit zone: **88u x 48u**, x 216 to 304, the row's full height. Leaving stays two taps: More, then Return.

The Android head keeps its attribution comment, as it has in `glyph()` now.

## 5. Targets and what each tap sends

On lift, on the same target it went down on, and only if it never became a scroll (section 6).

| Target | Hit zone (list coordinates) | Sends |
|---|---|---|
| `DIMMER` | x 172 to 216, y 0 to 48, unless at 10% | `brightness` = dimmer value |
| `BRIGHTER` | x 260 to 304, y 0 to 48, unless at 100% | `brightness` = brighter value |
| `CUTOUT` | x 0 to 308, y 48 to 96, if the phone has a cutout | `cutout` = 1 - current |
| `LEAVE` | x 216 to 304, y 96 to 144 | leave, as built (`events.leave`) |
| a tab | as built | nothing; the menu changes tab (More also sets `scroll` to 0) |
| outside the card | | nothing; the card closes |

A point is a list target only inside the window (card y 76 to 220). List y = card y - 76 + `scroll`.

As with zoom, the menu draws what comes back, not what it asked for. The server needs:

- the panel's brightness in percent;
- the current `cutout`;
- whether there is a cutout at all.

It redraws when any of them changes. `cutout` changes the panel's size, so the card and the handle are placed again
after it, as after a zoom.

## 6. Scrolling

**Today's three rows fill the 144u window exactly, so nothing scrolls**, and this section can be built with the
fourth row. It is specified now so that row costs nothing to add.

`scroll` is in u, `0 <= scroll <= most`, `most = max(0, 48 x rows - 144)`.

| When | What |
|---|---|
| finger down in the window | the target under it shows pressed at once. Remember `scroll0` and where it went down |
| moved more than **8u** (`MENU_SLOP`) from there, any direction | **a scroll**: the press goes away, the target becomes `SCROLL`, and nothing acts on lift. A drag that starts on the dimmer key does not dim |
| while scrolling | `scroll = clamp(scroll0 - (dy - 8u x sign(dy)), 0, most)`, with `dy` the vertical travel since down. The 8u taken off keeps it from jumping. Horizontal travel is ignored |
| the finger leaves the window or the card | it keeps scrolling: the touch is the menu's until it lifts |
| lift | nothing. **No fling.** A lift outside the card after a scroll does **not** close it |
| at either end | it holds there. **No bounce** |

**Scroll bar**, only when `most > 0`:

- 3u wide, radius 1.5u, thumb colour, at card x 323 to 326.
- Length `max(24u, 144 x 144 / (48 x rows))`, top at `76 + (144 - length) x scroll / most`.

**Back to the top** (`scroll = 0`) when the card opens and when More is tapped. A value change keeps it.

**Clipping**: draw the list into its own canvas, 308u x (48 x rows), and put rows `scroll` to `scroll + 144` of it on
the card. A scroll step then copies and draws no shapes. `draw.c` gains one function for that:

```c
/* src's rows from src_y, rows of them, over c at x, y: premultiplied, as the shapes are. */
void draw_picture(const struct canvas *c, const struct canvas *src, int x, int y, int src_y, int rows);
```

Until a fourth row exists the list can be drawn straight onto the card, and `draw_picture` is not needed.

## 7. Glyphs

24u grid, scaled to the box, round caps, stroke 1.75u unless said, with `LINE` and `OUTLINE` as in `glyph()`.

| Name | Construction |
|---|---|
| `sliders` (More tab) | `LINE` (4,8)-(20,8) and (4,16)-(20,16); filled circles r 3 at (15,8) and (9,16) |
| `sun` (Brightness) | `draw_ring` centre (12,12) r 3.5; rays (12,3.5)-(12,6), (12,18)-(12,20.5), (3.5,12)-(6,12), (18,12)-(20.5,12), (6,6)-(7.75,7.75), (16.25,16.25)-(18,18), (18,6)-(16.25,7.75), (7.75,16.25)-(6,18) |
| `notch` (Camera) | `OUTLINE(6, 2, 18, 22, 3, 1.75)`; filled rounded rect x 9.5..14.5, y 2..5, radius 1.5 (the notch hanging from the top edge) |
| `android` | as built |
| `minus`, `plus` | as built, in a 14u box on the 28u keys |
| switch | not a glyph: the rounded rect and the circle of section 4 |

`draw.c` gains nothing for these. No new big glyphs. New Cantarell strings, all ASCII: More, Brightness, Use the
camera area, No camera cutout, Android, Return.

## 8. In menu.c

- `MENU_CARD_H`, `MENU_STAGE_Y`: section 1.
- `enum menu_tab`: `MENU_ANDROID` becomes `MENU_MORE`; its stage is the list.
- `card_target()`: on More, section 5's zones. `act()`: `DIMMER`/`BRIGHTER` and `CUTOUT` call `ask()` with the new
  settings; `LEAVE` as now.
- With a fourth row: `scroll`, `scroll0` and the `SCROLL` target in `server->menu`, and the move handling of
  section 6 in `menu_finger()`, which today ignores moves of card targets (`if (down) return;`).

## 9. Not decided here

- **The 26u taller card.** Every tab is a little taller, and Rotate, Zoom, Touch and Speed get 13u more air above
  and below their stage. The alternative (40u rows, no change) is in section 1.
- **Brightness without takeover.** Android's own brightness, auto-brightness included, may set the panel again
  behind Zygone's back. Whether the old level comes back on leaving is for whoever maps `brightness` to the
  backlight.
- **The percent-to-backlight curve.** Linear is the simple answer, and the low steps will look bigger than the high
  ones.
- **"Use the camera area"** is my wording for the switch. "Full screen" was the other candidate, but it does not say
  which part of the screen is new.
