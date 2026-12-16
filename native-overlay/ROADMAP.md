# Native overlay: what's still missing

Everything the native overlay doesn't have yet, compared with Mathboard and the Electron overlay (`../overlay`, which loads `../index.html` in screen mode). Each item says where the original lives, so it can be ported rather than reinvented.

Priority: **P1** matters in a lesson, **P2** is clearly noticeable, **P3** is polish or an idea. Size: **S** under an hour, **M** a few hours, **L** a day or more.

Already done, for context: marker, nib, highlighter and eraser with the exact `ink.js` look; the stabiliser and the 90 ms stroke catch-up; undo and redo; clear with a fade; dotted paper; stop drawing with the menu folding and the ink fading; dragging and throwing the menu across monitors (the board follows); `--toggle`; palm rejection; the stylus eraser end; F12 fps; `diagnostics.txt`; the Pardus build. Also done: the settings panel (G1 text with FreeType and fontconfig, G6 panels, V14 pen panel with D10–D15, B8 right-click, and a menu size); D7 fill shapes (S), in the menu's last free place; the board leaves taskbars and docks uncovered (their monitor's work area, kept up to date); `make dist` for the single Pardus program; timed work paced to every 8 ms (holding still no longer redraws thousands of times a second); Mathboard's screen menu, laid out two wide by choice (grip on top, buttons in pairs; folded: grip, marker and nib, highlighter and close), with its button sizes, colours, shadow, the Lucide icons read from `index.html`, hover fades, each pen's colour bar); saved settings; shape snapping with the hold ring, lines and arrows that follow the pointer, Shift for straight lines, solid arrow heads, and `tests/compare-shapes.mjs` checking the port against `shapes.js`.

## Groundwork other items need

| # | What | Why | Size |
|---|------|-----|------|
| G3 | **HiDPI scaling.** The menu size can be set by hand now (100–200 %). Still to do: start at the screen's own scale (`Xft.dpi`, or the RandR monitor's size in mm), and scale pen sizes and the eraser too, as Electron does with devicePixelRatio. | On a 4K smart board, the menu starts small. | S |
| G5 | **Split `overlay.c`** (about 2,500 lines now, with the settings panel) into `board.c`, `menu.c`, `input.c`, `anim.c`, before it grows much further. | Code health. | S |

## Drawing: mechanics

| # | What | Where in Mathboard | Pri | Size |
|---|------|--------------------|-----|------|
| D3 | **Snap sound or feedback.** The overlay mutes sounds, so maybe a brief visual pulse instead. | `Sounds.play('snap')` | P3 | S |
| D6 | **Snapping to the paper's dots** when dotted paper is on: line ends and shape corners snap to dots. | `dotSnapper`, `shapeToDots`, `DOT_SNAP_PX`, `SHAPE_DOT_SNAP` | P2 | M |
| D9 | **Highlighter shapes drawn with the nib**, so snapped highlighter shapes keep the chisel look. Today they're stroked round, like the marker's. | `nibShape`, `Ink.nibPath` (not ported yet) | P2 | S |
| D16 | **Reset colours**, once there are custom colours (D17). "Reset this pen" is done. | `reset-colors` | P3 | S |
| D27 | **The settings panel's finer points:** click a slider's value to type one (`typeableValue`); hover and switch fades (0.16 s), the panel's 0.98 scale as it opens; the "Gestures and keys ?" hint (with V16). | `style.css`, `app.js` | P3 | S |
| D17 | **Custom colours:** a "+" next to the swatches opens a colour picker; picked colours are kept as swatches (up to 8), and right-clicking one removes it. Needs a native colour picker (hue ring or square) in a panel. | `custom-color`, `MAX_SWATCHES`, `COLORS_KEY` | P2 | M |
| D18 | **Spotlight (L):** dims everything except a circle around the pointer; `[` and `]` change its size; pens don't draw while it's on. A see-through dark window with a hole would do it, with no per-frame cost. | `#spotlight`, `setSpotlight`, `resizeSpotlight` | P2 | M |
| D19 | **Invert pen** (difference blend). Impossible over live apps with a compositor. Without one, it could invert against the backdrop picture. | `INVERT`, `#invert` | P3 | M |
| D20 | **Undo after reopening:** the Electron overlay starts clear, but Undo brings back the last session's drawing. Save strokes on close and load them as one undoable step. | Electron overlay README; `store.js` | P2 | S |
| D21 | **Autosave while drawing,** so a crash mid-lesson doesn't lose the board. | — | P2 | S |
| D22 | **Delete key** removes the stroke under the pointer. | `Delete` handler in `app.js` | P3 | S |
| D23 | **Pen pressure** from tablets and smart-board pens (XI2 valuators): thinner when lighter. New feature: Mathboard only thins by speed. | — | P3 | M |
| D24 | **Check the stabiliser against `app.js`,** with a node harness like `tests/compare.mjs` that drives `pull`, `stringLength`, `reel` and `catchUpPlan` with the same pointer paths. | `app.js` 1595–1720 | P2 | M |
| D26 | **Faster, smoother tip.** `fitter_current` refits the whole unfrozen tail every frame, and `radii` runs over the whole stroke each frame. Make both incremental so very long strokes stay cheap on slow PCs. | `ink.c` | P2 | M |

## Menu: look

| # | What | Where in Mathboard | Pri | Size |
|---|------|--------------------|-----|------|
| V4 | **Pressed state:** buttons dip slightly while held (`transform` 0.12 s). | `style.css` 509 | P2 | S |
| V5 | **Key letters on the tool buttons** (D, F, G, E, S), small and dim in a corner. | `#toolbar .tool kbd` | P2 | S, with G1 |
| V7 | **Swatch selection ring:** the ring grows in (0.15 s) rather than appearing. | `#toolbar .swatch::before` | P3 | S |
| V8 | **Red hover on Clear?** Not in the screen menu as it stands: `#toolbar .icon-btn:hover` outranks `.icon-btn.danger:hover`, so Clear goes dark like the rest. Only if Mathboard changes. | `style.css` | P3 | S |
| V9 | **Tooltips** on hover after a short delay, with the button's name and key (for example "Undo (Ctrl+Z)"). | `title=` attributes | P2 | M, with G1 |
| V11 | **Unfolding near the bottom:** if the full menu wouldn't fit below where the short one is, it rises to fit as it unfolds, animated. Today the menu is just kept clear of the bottom. | `unfoldScreen` (`rise`) | P3 | S |
| V12 | **Dotted paper fades** in and out (0.28 s and 0.16 s). Could be a separate paper window under the board with an opacity animation, so it costs nothing per frame. | `#paper`, `html.screen-paper #paper` | P2 | M |
| V13 | **Custom cursors:** Mathboard's crosshair, and an eraser cursor that shows the eraser's real size. Today the eraser uses the X `dotbox` cursor. Needs libXcursor or libXrender ARGB cursors. | `updateCursor` | P2 | S |
| V15 | **Close confirmation:** "Close Mathboard Overlay? It opens clear next time; press Undo to bring this drawing back." with Cancel and Close, sliding out to the right of the close button; Esc cancels. | `#quit-confirm`, `launcher.js` `openBox` | P1 | M, with G1/G6 |
| V16 | **Key help (?):** the gestures and keys list, as in Mathboard. | `<dl>` in `index.html` | P3 | M, with G1 |
| V17 | **The board's shadow and edge** while the full menu unfolds over apps: check it reads well over both dark and light apps. | — | P3 | S |
| V18 | **Reduced motion:** honour GNOME's "animations off" (`gtk-enable-animations` via XSETTINGS) by shortening the animations, as Mathboard does with `prefers-reduced-motion`. | `reducedMotion` | P3 | S |
| V19 | **App icon** on the window (`_NET_WM_ICON`, from `icons/app-512.png`), for window switchers. | — | P3 | S |

## Menu: behaviour

| # | What | Pri | Size |
|---|------|-----|------|
| B1 | **Collapsed menu dragging:** check it works while drawing is off, and that a throw there also moves the board's monitor. | P1 | S |
| B2 | **Keep the menu above other always-on-top windows** on window managers other than GNOME (XFCE on Pardus especially). Raising it on VisibilityNotify may not be enough under a compositor. Test on Pardus. | P1 | M |
| B3 | **Monitor hotplug** (a projector plugged in mid-lesson): listen for RandR changes, re-read the monitors, keep the menu on screen, and move the board if its monitor went away. | P1 | M |
| B4 | **Screen resolution change** on the board's monitor: resize the board and keep the ink. | P2 | S |
| B5 | **Draw on both monitors at once,** as an option: one board spanning every monitor (`_NET_WM_FULLSCREEN_MONITORS`). | P3 | M |
| B6 | **Built-in global shortcut** to toggle drawing (for example Ctrl+Alt+D through `XGrabKey`), so teachers don't have to set one up in system settings. | P2 | S |
| B7 | **Give focus back to the app that had it** when drawing stops, instead of to whatever is under the pointer. | P2 | S |
| B10 | **The board doesn't follow the menu back to the first monitor.** With two monitors, starting on the second and putting the menu down on the first, GNOME keeps the full-screen board on the second (and the menu is shifted back with it). The first monitor to the second works. Size hints and `_NET_WM_FULLSCREEN_MONITORS` didn't help; the build before the menu and shapes work did the same. `--bench` shows it when the saved menu is on the second monitor. | P1 | M |
| B9 | **Keyboard:** I (negative) and N/M/T are Mathboard-only. In the overlay, add L (spotlight), S (fill shapes) and `[` `]` (spotlight size). | P2 | S |

## Touch, pens and smart boards

| # | What | Pri | Size |
|---|------|-----|------|
| T1 | **Test on a real touch screen or smart board.** XI2 touch is written but has only been compiled. Check that a palm (second touch) doesn't break the stroke, and that dragging the menu by touch works. | P1 | S (needs the hardware) |
| T2 | **Test stylus eraser detection** (by device name containing "eraser") on a Wacom tablet or a smart board pen. | P2 | S |
| T3 | **Touch gestures:** two fingers to undo? Not in Mathboard, so only as an idea. | P3 | — |

## System, packaging and robustness

| # | What | Pri | Size |
|---|------|-----|------|
| S1 | **An apps-menu entry and icon,** like the Electron AppImage's `addToAppsMenu`: a `.desktop` file in `~/.local/share/applications`, written on first run. No admin rights needed. | P1 | S |
| S2 | **A `.deb` for Pardus,** for machines where IT installs software. | P2 | S |
| S3 | **Pardus testing:** GNOME and XFCE editions, with and without the compositor, on the actual school PC. Check `diagnostics.txt` and F12. | P1 | S (needs the PC) |
| S4 | **Frozen backdrop without a compositor:** refresh the screen picture each time drawing turns on (done), and maybe offer "refresh background" when apps underneath have changed. | P3 | S |
| S5 | **XWayland:** the screen can't be read and staying on top is unreliable. Detect this and say so once (needs G1). | P3 | S |
| S6 | **Record fps in the diagnostics** over a whole session (the slowest seconds, not just averages), so a school run explains itself. | P2 | S |
| S7 | **Tests in a virtual X server** (Xvfb, if it can be installed) so `--bench` and interaction tests can run without covering the screen. | P3 | M |
| S8 | **Memory:** five screen-sized buffers (about 40 MB at 1080p, 160 MB at 4K). Fine for now; the `live`, `tip` and `fx` masks could shrink to the stroke's area if old PCs struggle. | P3 | M |

## In Mathboard only (probably not for the overlay)

Neaten handwriting (N), maths typesetting and solving (M), sticky notes (T), pictures and paste, graphs, connectors that attach lines to notes, boards and their paper choices, zoom and pan, negative mode (I), sounds, export and import. The overlay is for drawing over other apps; these stay in Mathboard itself.

## A suggested order

1. ~~Groundwork: G4, G2, V2, V3~~ and ~~drawing: D1, D2, D4, D5, D8~~ are done.
2. **Monitors:** B10 (the board not following the menu back).
3. **Panels:** V15 close confirmation, D17 custom colours, D27.
4. **School safety:** S1 apps-menu entry, B3 hotplug, G3 HiDPI, D20/D21 keeping the drawing.
5. **The rest,** by priority.
