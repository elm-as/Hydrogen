# ADR 0011: Graphics, Windows and Input Events

- **Status:** Accepted (2026-12-14)
- **Date:** 2026-12-14

## Context
H6 asks that a user interact with several native windows using the keyboard and the mouse (ROADMAP). ARCHITECTURE.md places the compositor in user space once processes, memory and IPC are stable enough. H3 to H5 give processes, files and a shell, but there is no IPC and no shared memory yet. This ADR fixes the pixel format, who owns the screen, how windows share pixels with the compositor and how input reaches applications (decision 9 in `DECISIONS-NEEDED.md`).

## Decision

### Pixel format and drawing
- One pixel format everywhere above the kernel: 32-bit `0xAARRGGBB` in memory order B, G, R, A (little endian), premultiplied alpha. The compositor converts to the framebuffer's own layout when it copies to the screen.
- Drawing is done in software by a project-owned user library, `libgfx`: fill, blit with alpha, lines, rectangles with rounded corners, 8x8 and 8x16 bitmap text, image blits.

### Kernel primitives (new system calls, appended, ABI version stays 1)
| No. | Name | Purpose |
|---|---|---|
| 17 | fb_acquire | Map the framebuffer into the caller and return its geometry. Only one owner; the kernel text console stops drawing and keeps logging to serial. Released at exit. |
| 18 | shm_create | Create a shared memory object of n pages, return a handle (an fd). |
| 19 | shm_map | Map a shared memory handle into the caller, return its address. |
| 20 | chan_create | Create a message channel pair (two fds). |
| 21 | chan_send | Send one message of at most 256 bytes, optionally carrying one fd (to pass a shm handle or a channel end). |
| 22 | chan_recv | Receive one message; blocks unless `HY_NONBLOCK` is given. |
| 23 | input_read | Read input events (owner of the screen only). |
| 24 | poll | Wait until one of several fds (channels, input) is readable, with a timeout in ms. |
| 25 | service_register | Publish a channel end under a name such as "compositor". |
| 26 | service_connect | Connect to a named service and get a new channel end. |
| 27 | uptime_ms | Milliseconds since boot, for animations and the clock. |

- Shared memory and channels are reference-counted kernel objects behind fds, released when the last fd closes or the process exits.

### Input
- PS/2 mouse on IRQ 12 (standard 3-byte packets, scroll wheel if the IntelliMouse sequence works).
- One kernel event queue with fixed 32-byte events: key down/up (scan code, character from the active layout, modifiers), mouse move (dx, dy), button down/up, wheel.
- While a process owns the screen, keys go to that queue instead of the text console line discipline.

### Compositor (`/bin/compositor`, user space)
- Owns the screen and input. Clients ask it, over the "compositor" service channel, for a window of a given size; it creates the shm surface, sends the handle back, and the client draws into it and sends "damage" messages.
- It composes a wallpaper, the windows (title bar, close button, focus, drag to move, z-order on click), a mouse cursor and a small bottom bar with a clock and a launcher. Output is double-buffered in its own memory, then the changed rectangles are copied to the framebuffer.
- It sends clients key events (focused window only), mouse events (window under the pointer, relative coordinates), resize-free "close" requests and frame ticks.
- Starting it: the shell command `gui`. Leaving it (Ctrl+Alt+Backspace or the bar's exit button) returns the screen to the text console.

### First graphical applications
- `term`: a window running `/bin/sh` through a channel-based console (stdin/stdout redirected to channels). This needs fd redirection in `spawn`: an optional fd map argument.
- `clock`, `viewer` (shows an image from the initramfs or `/data`), `paint` (draw with the mouse, save to `/data`).

### Assets (images, cursor, animations)
- Only assets with a clear free licence: CC0, public domain, or a licence that allows redistribution with attribution, recorded in `THIRD_PARTY.md` with source URL, author, licence and checksum.
- Assets are converted at build time by a host tool, `tools/host/mkimage`, into a project format `.himg` (header, width, height, frame count, frame delay, raw premultiplied pixels). No image decoder runs inside Hydrogen yet. The tool reads PNG and GIF through `stb_image` (public domain / MIT, host-only, version pinned and documented).
- A boot splash animation is shown by the compositor while it starts. The kernel stays text-only.

## Acceptance (H6)
- Host tests: `libgfx` drawing and blending checked pixel by pixel; `.himg` conversion round trip; channel and shm reference counting in a kernel unit test.
- QEMU (scripted with `sendkey`, `mouse_move` and `mouse_button` through the monitor):
  - `gui` starts the compositor and the screenshot shows the wallpaper, the bar and the cursor;
  - two windows (`term` and `clock`) open; a click focuses one and a drag moves it (checked by screenshot);
  - typing in `term` runs `ls /bin` and the output appears in the window;
  - closing a window frees its surface; leaving the GUI returns to the text shell, and the kernel leak check still reports 0 frames and 0 heap bytes.
- Errors: a second `fb_acquire` gets `HY_EBUSY`; bad shm/channel handles get `HY_EBADF`; oversized messages `HY_EINVAL`.

## Consequences
- IPC and shared memory arrive with H6. They will serve other services later (network, audio).
- Software rendering at 1280x800 is fine under QEMU and on dual-core era CPUs if only damaged rectangles are redrawn. GPU acceleration is out of scope.
- `.himg` keeps decoders out of Hydrogen for now. A native PNG decoder can come later as a library.

## Implementation notes (H6, 2026-12-14)
- Done: every call of the table; the PS/2 mouse and the event queue; Left Alt as `HY_MOD_ALT`; `libgfx` (fills, blending, rounded rectangles, lines, discs, rings, gradients, blits, 8x8 text); the compositor `/bin/gui` with wallpaper, windows (title bar, close button, focus and raise on click, drag to move), cursor, bar with launcher and clock, and a startup animation; the apps `term` and `clock`.
- Changes from the text above:
  - `spawn` takes the fd map as its third argument. A `-1` entry, or no map, gives the child the caller's own fd (inherited), so programs started from the terminal window print there.
  - `chan_send` takes `HY_NONBLOCK` too: the compositor drops events for a client whose queue is full instead of blocking.
  - read() and write() also work on a channel (one message per call), which is how `sh` runs inside `term`.
  - `sh` exits when its input reaches end of file.
  - The startup animation and the wallpaper are drawn by code. No third-party image is used yet, so `mkimage`, `.himg` and `stb_image` are not added.
- Second step (same day): `shm_unmap` (call 28) frees a closed window's surface; the compositor redraws and copies only the damaged rectangle (`libgfx` surfaces gained a clip rectangle); `.himg`, `tools/host/mkimage` with `stb_image`, and the first asset (the Apollo 17 photo of the Earth, public domain); the apps `viewer` (shows a `.himg`, animated when it has several frames) and `paint` (draws with the mouse, saves to `/data/dessin.himg`).
- Not done: the mouse wheel; no animated GIF asset is shipped yet (the format and `viewer` support frames).
