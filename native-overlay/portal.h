// A picture of the screen from the desktop's screenshot portal (xdg-desktop-portal), for Wayland desktops, where
// an X program can't read the screen itself. GIO is loaded only when it's asked for, so the program doesn't need it.
#pragma once

// Asks for a picture of the whole screen (interactive: the desktop's own screenshot tool, where the user picks the
// part). parent: the window asking, as "x11:<hex id>", or "". 1 if it was asked.
int portal_shot_start(const char *parent, int interactive);
// Whether the answer came: 0 not yet, 1 the picture (*path: its file, to free), -1 refused or failed, -2 cancelled.
// Call it often while waiting; it runs GIO's work.
int portal_shot_poll(char **path);
// Forgets the question (its answer, if it comes, is dropped).
void portal_shot_cancel(void);

// GNOME's own screen recording service (org.gnome.Mutter.ScreenCast, as screen sharing uses): one frame of the
// screen's area x, y, w x h, silently (no shutter sound or flash), through PipeWire and GStreamer, loaded only
// now. 0xffRRGGBB pixels, *ow x *oh, malloc'd; NULL if that isn't there (another desktop) or it fails in time.
#include <stdint.h>
uint32_t *mutter_shot(int x, int y, int w, int h, int *ow, int *oh);
