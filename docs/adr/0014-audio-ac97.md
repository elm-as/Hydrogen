# ADR 0014: Sound with an AC'97 driver

- **Status:** Accepted (2026-12-14, the owner said "Go" to sound as the first H9 step)
- **Date:** 2026-12-14

## Context
H9 lists audio first. DOOM (H8) runs silent. Hydrogen has PCI enumeration (ADR 0009) but no sound device driver and no audio system call.

## Decision

### Device: Intel AC'97 (ICH, PCI 8086:2415)
- QEMU emulates it (`-device AC97`), and many PCs from about 1998 to 2008 have an AC'97 codec, which fits the "old PCs" goal (issue #6). Intel HD Audio is more common on newer machines but much more complex; it can come later.
- The registers are I/O ports: BAR0 is the mixer (NAM), BAR1 the bus master (NABM). No IRQ is used: the driver reads the current buffer index when it is called.
- Output format, fixed: **48 000 Hz, 16-bit signed, stereo** (4 bytes per frame). It is the AC'97 default rate, so no variable-rate support is needed.
- Ring: 32 DMA buffers of 4 KiB (1024 frames, about 21 ms each), so up to about 0.68 s queued. Buffer underrun policy: play silence.

### System call (ABI addition, number 29)
`long hy_audio_write(const void *samples, size_t len)`
- Queues PCM data in the format above. Returns the number of bytes accepted; blocks while the ring is full and nothing could be accepted.
- `len` 0 flushes: a partly filled buffer is padded with silence and queued.
- `-HY_ENODEV` when there is no sound device.
- One stream: two programs writing at the same time are mixed by nobody. A sound server can come later if needed.
- `HY_SYS_COUNT` becomes 30.

### Programs
- `/bin/musique`: plays a short melody (square waves); a quick way to hear that sound works.
- DOOM sound effects through DoomGeneric's sound module interface, if it fits in this step (sound lumps are 8-bit PCM, resampled to 48 kHz and mixed in the platform layer).

### Tests
QEMU records the AC'97 output to a WAV file (`-audiodev wav`). `test-audio` runs `musique` and checks the file: not silent, and the first note has the expected pitch (counted from zero crossings), with no kernel leak.

## Consequences
- `tools/qemu.sh` adds an AC'97 device. In `run` mode the sound goes to the PC speakers (`dsound` on Windows); tests use `none` or `wav`.
- On hardware without AC'97, programs get `-HY_ENODEV` and stay silent.

## Implementation notes (2026-12-14)
- Driver `kernel/src/drivers/ac97.c`: cold reset, mixer at 0 dB, PCM out ring of 32 x 4 KiB DMA buffers with "play silence on underrun"; after an underrun the next write resumes from the buffer after the one the hardware stopped on. A full ring makes `audio_write` sleep a tick and retry (`RESTART_SLEEP`).
- `musique` plays "Au clair de la lune". `test-audio` (6 checks) found the first note at 522 Hz (C5 is 523 Hz), 11 notes, 6.0 s of sound. QEMU records at 44100 Hz (it resamples), and only writes the WAV sizes when it exits cleanly, so the test reads the header by hand.
- DOOM: `user/apps/doom/i_hydrogen_sound.c` is DoomGeneric's sound module (16 channels, DMX lumps resampled to 48 kHz, mixed about 90 ms ahead of real time). `FEATURE_SOUND` is on; DoomGeneric's `i_sound.c` includes `SDL_mixer.h` without using it, so an empty stand-in sits in `user/apps/doom/shim/`. No music yet (MUS needs an FM synthesizer). `test-doom` records a WAV and checks that the game made sounds.
- Found on the way: `-w` was applied to the Hydrogen DOOM files too, hiding their warnings; it now applies to the third-party sources only.
