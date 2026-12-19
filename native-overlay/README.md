# Mathboard Overlay (native)

Mathboard's pens over the whole screen, as a small C program for school computers without a GPU, where the Electron overlay (`../overlay`) ran at about 4 fps.

Everything is drawn on the CPU into one shared-memory image. Each frame only the few pixels that changed around the pen are redrawn and sent to the X server.

On a desktop PC the program's own work per frame is about 0.1 ms, measured until the X server has the pixels. A compositor's repaint comes on top of that and isn't counted. 60 fps allows 16.7 ms per frame, so a school PC has a lot of room, but only a run there shows the real number (F12, and `diagnostics.txt`).

The ink comes from `ink.c`, a line-by-line port of Mathboard's `ink.js`, and shape snapping from `shapes.c`, a port of `shapes.js`. `make test` checks both against the originals (smoothing, line widths, tapers and settling; which shape a sketch becomes, and its corners), and they match. The stabiliser is ported too, including how the end of a stroke catches up with the pointer along its path over 90 ms once it's lifted, but isn't checked against the original the same way.

The menu is Mathboard's screen menu laid out two wide (the grip across the top, then the buttons in pairs, 85 × 365 px, so it fits a 768 px projector), with the same button sizes, colours, shadow and hover fades as `style.css`, and the same Lucide icons, read from the `<symbol>`s in `../index.html` when building (`gen-icons.sh` writes them into `icon-data.h`, which is kept in the repository, so the program needs no files beside it). The few icons Mathboard's page doesn't have (the scissors) are in `icons.c`. The animations follow Mathboard's timings and easing. Fading the ink uses the window's opacity, which the compositor draws, so it costs the overlay nothing. Without a compositor, the ink appears and disappears without fading.

```bash
make            # ./mathboard-overlay, for this computer
make pardus     # ./mathboard-overlay-pardus, which also runs on Pardus 23 and newer (glibc 2.36)
make dist       # dist/mathboard-overlay: that build as the one file to hand out
make test       # compare the ink and shapes with ink.js and shapes.js (needs node)
```

Building needs `gcc` and the X11, FreeType, fontconfig and zlib headers (`libx11-dev libxext-dev libxi-dev libxrandr-dev libfreetype-dev libfontconfig-dev zlib1g-dev`). Running needs only `libX11`, `libXext`, `libXi`, `libXrandr`, `libfreetype`, `libfontconfig` and `libz`, which every X11 desktop has (on Wayland, snips also use `libgio`, loaded only there). The settings panel's words are in the system's sans font (Mathboard's `system-ui`), found with fontconfig; without a font it still works, without words. Copy `dist/mathboard-overlay` to the school computer (a USB stick is fine) and double-click it, or run `./mathboard-overlay`; no install or admin rights are needed. The first time it runs, it keeps a copy of itself in `~/.local/share/mathboard-overlay` and adds **Mathboard Overlay** to the apps menu (with Mathboard's icon), so next time it can be found there, stick or no stick; a newer copy run later replaces it. `MATHBOARD_NO_INSTALL=1` skips this. It's one 200 KB program, built for Pardus 23 and newer as a plain executable (not PIE, which GNOME Files mistakes for a library and won't open). If a copy lost its "executable" permission, tick "Allow executing file as program" in its Properties, or run `chmod +x mathboard-overlay`.

Run `MATHBOARD_REDUCED_MOTION=1 ./mathboard-overlay` to skip interface transitions. Dragging and throwing the toolbar still work.

## Using it

- **Pens:** fountain pen or marker (D), calligraphy nib (F), highlighter (G) and eraser (E), each with its colours. The right mouse button and a stylus's eraser end also erase.
- **Fountain pen** is the top-left nib icon (D). The angled chisel (F) is for calligraphy. It starts at 13 px with sharp tips, pressure-independent width and 4% stabilisation. Hold still to snap shapes. Click the selected pen again and turn off **Fountain pen** to return to the marker. Both styles remember their own thickness and stabilisation and share the same colour.
- **Shapes:** hold still for about a second (0.9 s, longer than Mathboard's 0.55 s, so pauses while writing don't snap) at the end of a stroke and it snaps to a line, arrow, circle, ellipse, rectangle, triangle or polygon; a ring fills round the pointer for the last half of the hold. Keep holding and a line or arrow follows the pointer until you let go; move away and other shapes go back to your stroke. Hold Shift while drawing for a straight line.
- **Menu buttons:** undo and redo (Ctrl+Z, Ctrl+Y), dotted paper, clear the screen, settings, stop drawing (Esc), snip (the scissors), and close. Resting the mouse on a button for half a second shows its name (no keys are named: the classrooms it's for have no keyboard, though the keys work where there is one). Close asks for a second click: the first turns it red and says "Click again to close" for 3 seconds, so a stray tap doesn't end the lesson (a double-click closes at once).
- **Snip:** click the scissors, then drag over a part of the screen; or just click to take the whole screen (the **Cancel** button on the hint at the top cancels; with a keyboard, Enter and Esc work too). The screen stands still and dims while you choose, so what you get is exactly what was shown: the ink and the apps under it, without the menu, at the screen's full resolution (a lossless PNG, never scaled down). The picture is put on the clipboard (paste it anywhere with Ctrl+V) and saved in the Pictures folder, under Mathboard (`~/Pictures/Mathboard`, or `~/Resimler/Mathboard` on a Turkish system), named by the time. No message: instead the screen zooms in on it at once, so the part fills the screen beside the menu with a white border, and the rest of the screen carries on round it at the same zoom, at half brightness (smoothly scaled, so a small part of a slide becomes readable from the back of the class), on a page of its own to draw on: the drawing from before is set aside meanwhile. The scissors stay lit meanwhile: pressing them again (or Esc, or the arrow) goes back to the screen (then Ctrl+V pastes the snip in your apps); what was drawn on it is cleared (Undo brings it back) and the drawing from before returns. Snip is in the folded menu too, so with drawing off it takes a picture of your apps (drawing turns on to show it). When the overlay closes, it hands the picture to the desktop's clipboard manager, where there is one, so it can still be pasted.
- **Settings** (the sliders button, or right-click a pen, or click the chosen pen again): Mathboard's pen panel, for the chosen pen or the eraser: thickness presets and slider, stabiliser, nib angle, sharp ends (marker), show the stabiliser's string, straight lines (highlighter), fill closed shapes (S: closed shapes that snap are filled at 22 % of their colour, as in Mathboard), the eraser's size and "erase highlighter only", and reset. Changing the nib angle or the marker's ends redraws that pen's strokes, as in Mathboard. Below them, **Menu size** makes the menu and panel 100, 125, 150 or 200 % as big. Until it's set, it follows the desktop's own scale (`Xft.dpi`), so on a 4K screen scaled to 200 % the menu starts at 200 %. Esc or a click outside closes the panel.
- **Moving the menu:** drag the dots at its top, or flick it and let go while it's still moving: it glides on, slows down, and stops dead at the edge of the screen. It stays on screen, and it's back in the same place next time.
- **Stop drawing** fades the ink out and folds the menu to its pens, snip and close, in the same place, so clicks and typing reach your apps. Pick a pen to draw again: the menu unfolds and the ink fades back in as you left it. If the overlay gets minimised, it does the same, so the pens are still there to bring it back.
- **Language:** the words (the settings, the snip's hint and messages) are in Turkish when the system's language is Turkish (`LANG=tr_TR...`), else in English.
- **Clear** fades the drawing out; Undo brings it back.
- **The drawing is kept:** it's saved (`~/.config/mathboard-overlay/drawing`) a moment after each change and on closing, so a crash or an accidental close doesn't lose it. The overlay opens clear next time, and **Undo brings the last drawing back**.
- **The first time** it runs, a message at the bottom says the two things nobody guesses: the whole screen is for drawing now, and the arrow (or Esc) gives the apps back.
- **Settings are kept:** the pen you had, every pen's colour and settings, the eraser's, the dotted paper and the menu size come back next time (`~/.config/mathboard-overlay/settings`).
- **The taskbar stays usable:** the board covers its monitor's work area, so taskbars, panels and docks stay visible and clickable (GNOME's per-monitor work areas, or the panels' reserved edges elsewhere). If a panel changes, the board fits again.
- **Toggle from a keyboard shortcut:** in your system settings, add a shortcut that runs `mathboard-overlay --toggle`.
- **Touch:** a second touch, like a palm, doesn't break the line being drawn.
- **F12** shows the frame rate and the average time per frame while drawing.

## When something is off

On startup and when it closes, it writes `~/.config/mathboard-overlay/diagnostics.txt`. It records the screen size, whether a compositor is running, whether shared memory works and, after a session, how long frames took while drawing.

- **No compositor** (some window managers, or compositing switched off): a window can't be see-through. The overlay then shows a still picture of the screen taken when drawing starts, so videos underneath look paused until you stop drawing. If even the picture can't be taken (XWayland), it draws on a white page.
- **More than one monitor:** the overlay covers one monitor at a time (less its taskbar). Drag or throw the menu onto another monitor and the overlay moves there when you let go, ink and all. It starts on the monitor where you last left the menu.
- **Wayland** (e.g. GNOME's default session): it runs through XWayland. Tested on GNOME 50, the menu, drawing, keys and staying above other windows all work as on X11. An X program can't read the screen there, so snips ask the desktop for the picture instead: on GNOME, one frame from its screen recording service (as screen sharing uses, through GIO, PipeWire and GStreamer, loaded only then), silently, with no question, shutter sound or flash. Elsewhere, or if that fails, its screenshot portal: the first time, it asks once "Allow … to take screenshots?" and plays its shutter sound; after Allow, snips work as on X11. After Deny (or on a desktop that won't ask), snips open the desktop's own screenshot tool instead, where you pick the part and press its round button; the picture is then saved and copied the same way. The still picture for the no-compositor case can't be taken there (it draws on a white page), but Wayland desktops always composite.
- `./mathboard-overlay --bench` draws test strokes with every pen, snaps a few sketched shapes, and prints how long frames took, counting until the X server has put them on screen. It ignores the real mouse meanwhile and doesn't save settings or the menu's place. With `MATHBOARD_DUMP=<path>` it also writes the menu (folding, hovered), the hold ring and the shapes as PPM images. `MATHBOARD_NO_COMPOSITOR=1` and `MATHBOARD_NO_SHM=1` force the fallbacks for testing.

## Not here yet

Compared with Mathboard and the Electron overlay, these are missing:

- snapping to the paper's dots, filled shapes, and highlighter shapes with the chisel nib look;
- custom colours, typing a slider's value, and the key help;
- the invert pen, which can't work over other apps without reading the screen back;
- notes, maths and boards, which stay in Mathboard itself.

