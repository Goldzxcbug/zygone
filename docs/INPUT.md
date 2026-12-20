# Touch, mouse and keyboard

How fingers, a mouse, a keyboard and the phone's own keys reach a desktop. All of it works with and without
`--takeover`. The commands are in the [command line reference](USAGE.md).

A desktop that runs inside Zygone cannot read a mouse or a keyboard itself. It only hears what Zygone tells
it over the Wayland socket, so the settings on this page are Zygone's, not the desktop's.

## Touch

The touchscreen belongs to the desktop for as long as it is shown, and Android gets no touches. A desktop
made for fingers, such as Plasma Mobile or Phosh, needs nothing more.

Plain touch has no mouse buttons. A desktop made for a mouse has buttons too small for a finger, and XFCE
opens no menu for a finger that is held on its desktop. For that there is touchpad mode.

## Zygone's menu

A thin bar sits on the right edge of the screen, at the height of a thumb. Tap it, or swipe in from it, and a
card opens beside it, like a monitor's own menu, with a tab for each setting:

| Tab | Does |
|---|---|
| Rotate | Turns the picture a quarter either way, as [`zygone rotate`](USAGE.md#rotate) does |
| Zoom | Shows it 25 percent smaller or larger, from 50 to 300, as [`zygone scale`](USAGE.md#scale) does |
| Touch | Touchscreen or touchpad, below |
| Speed | The [mouse's speed](#the-mouses-speed), a quarter slower or faster |
| More | A list of the smaller settings, below |

More has a row for each. Drag the list up for the last one:

- **Keyboard** shows [Zygone's own keyboard](#zygones-keyboard) at the bottom of the screen, or hides it.
- **Use the camera area** lets the desktop have the strip beside the camera too. Off, as at first, the screen
  begins below the camera, and the strip stays black. Phones without a cutout show the row dimmed.
- **Brightness** of the phone's screen, 10 percent dimmer or brighter, on the same scale as Android's own
  slider. With Android's UI on, Android keeps it as its own brightness, so it is still set when you go back.
  During `--takeover` it lasts until Android comes back.
- **Android** and its Return button: back to Android, as Volume Down held for 5 seconds does. See [the
  phone's own keys](#the-phones-own-keys).

A tap anywhere beside the card closes it. To move the bar, hold a finger still on it for half a second, then drag
it up or down, or across to the other edge. It stays where it was put the next time, and fades when it has not
been touched for a few seconds. A finger that rests on the edge and lifts without moving does nothing.

Each choice is kept, as the commands keep theirs. The card turns with the picture and stays open, so the next
turn is one more tap.

The bar and the card are Zygone's, not the desktop's: a finger on them never reaches the desktop. So they work
even when a desktop has turned or scaled itself and its own touch no longer lands where it should. A touch that
starts in the bar's strip, about 6 mm wide, is the menu's: drag a window's scroll bar from below or above it.

## Zygone's keyboard

For a guest with no keyboard of its own, such as a terminal shown alone. Open it from the menu: More, then
Keyboard. It sits at the bottom of the screen, and the desktop or terminal is made shorter to stay above it, as
with Android's own keyboard. Close it from the same row, or on the keyboard with Fn and then Hide keyboard. That
takes two taps on purpose, so a stray thumb cannot take away the only way to type.

- The strip on top is the same on every page: Esc, Tab, Ctrl, Alt, `|`, `~` and the arrows, in vim's h j k l
  order.
- `?123` has the digits and the symbols a shell types most. `1/2` swaps its middle row for the rest, and `ABC`
  goes back to the letters. Fn has F1 to F12, Super, Home, End, Page Up, Page Down, Insert and Delete.
- `-`, `.` and `/` are on the bottom row of every page.
- A tap on a page key stays on that page. To type one symbol, hold the page key, tap the symbol with another
  finger, and let go: it goes back.
- Shift, Ctrl, Alt and Super stay down for the next key: tap Ctrl, then C, for Ctrl+C. Tap one twice to keep it
  down, and once more to let it go. Shift kept down is Caps Lock, which changes only the letters, so `-` stays
  `-`.
- A held key repeats, as on any keyboard.

Its keys reach the desktop as a keyboard's do, through the US layout, and its labels are US. Each visit starts
with it hidden.

## The touchscreen as a touchpad

On the phone, as root:

```
zygone touchpad on     # or off. At once, and from now on
```

Or tap the screen with three fingers. That goes to plain touch and back for this visit, and it is the way
when no keyboard is plugged in during a takeover, where there is no Android shell to type in. An on-screen
keyboard wants plain touch.

From a terminal in the desktop, `echo "touchpad on" > /run/zygone/control` does what `zygone touchpad on`
does, and `echo "mouse 60" > /run/zygone/control` what `zygone mouse 60` does. See
[From inside the guest](USAGE.md#from-inside-the-guest).

| Fingers | What they do |
|---|---|
| One, moving | the mouse, at the speed below |
| One, tap | left click |
| Two, tap | right click |
| Two, moving | scroll: what is under them goes with them |
| A tap, and a touch right after it | holds the left button until it lifts, to drag or select. Lifted at once: a double click |

A tap is a touch shorter than 200 ms that slides less than 2 mm. "Right after" is within 300 ms.

## The mouse's speed

A desktop cannot set it: it only hears where the pointer is, and Zygone decides that. On the phone, as root:

```
zygone mouse 60        # percent, at once, and from now on
```

The number goes from 10 to 1000 and is 150 until you set it. It is the speed of a plugged-in mouse and of
one finger in touchpad mode.

`zygone mouse` on a running visit also tells it the kept touchpad setting again, so it can undo a
three-finger tap.

## A USB mouse or keyboard

Plug it in, before or while the desktop runs. Zygone takes it for the desktop until the visit ends. The
keyboard's layout is always US. A desktop can set its own layout on top of that.

## The phone's own keys

| Key | Android's UI on | During `--takeover` |
|---|---|---|
| Volume Down | the desktop's volume down. Held for 5 seconds: Android's screen shows again, and the desktop waits for [`zygone show`](USAGE.md#show) | the desktop's volume down. Held for 5 seconds: ends the visit, and Android comes back |
| Volume Up | the desktop's volume up | the desktop's volume up |
| Power | Android's own | turns the screen off and on |

The volume keys are the desktop's while it is shown, so it shows its own volume as it changes. How loud
that is: see [Sound](SOUND.md#how-loud).

Without `--takeover`, Back to Android in the menu does what holding Volume Down does: Android's screen, its
touchscreen, its keys and its media volume are Android's again, while the desktop stays connected and waits, drawing nothing.
Apps in the container go on running. Android may turn its screen off soon after, as it does when an app stops
keeping it on.

Zygone does not take the touchscreen on a phone without a Volume Down key, because there would be no way to
get it back.

---

Previous: [Desktops](DESKTOPS.md) | Next: [Sound](SOUND.md)
