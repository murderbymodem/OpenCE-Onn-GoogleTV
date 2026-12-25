# OpenCE Onn GoogleTV: handoff notes

What to do when the workflow sends an email or opens an issue (conflicts,
failed builds, the token, rollbacks): [onn_googletv_runbook.md](onn_googletv_runbook.md).
What the fork adds (the 32-bit app, its settings): [onn_googletv_android.md](onn_googletv_android.md).
The standing rules for Claude sessions: `CLAUDE.md`.

State of the 32-bit Android (armeabi-v7a) port in the fork
`murderbymodem/OpenCE-Onn-GoogleTV` (renamed from OpenCE-AndroidTV on 2026-11-15), branch `armeabi-v7a` (the default and only long-lived branch; the fork has
no copy of upstream `OpenCommunityEdition/OpenCE`'s `main`: compare against
upstream itself).
Test device: Onn 4K Pro Gen 2 (2026), Amlogic S905X5M (4x Cortex-A55), Mali-G310,
OpenGL ES 3.2, Android 14, 32-bit userland, 3 GB RAM; and the Onn 4K Plus
(2026), the same but 2 GB RAM.

## What works

The game runs on the box: menus, server browser, campaign, internet multiplayer
(same network version as upstream), sound, controller. Releases build and
publish from GitHub Actions; the in-app updater installs them.

## The port (how the 32-bit app differs from upstream's 64-bit one)

- The game is still a "guest" image loaded by the app ("host"), but compiled as
  32-bit ARM ELF (`--target=armv7a-unknown-linux-musleabi -march=armv7-a
  -mfpu=neon -mfloat-abi=softfp -marm -fsigned-char`), not arm64_32/Mach-O.
  Image `halo_guest_armv7.elf`, linked at 0x88000000 like the arm64 one.
- `configure.py --android-abis armeabi-v7a` (or `arm64-v8a,armeabi-v7a`);
  build dirs `build/android/armv7/...`, jniLibs per ABI; Gradle gets
  `-Phalo.abis`. `--android-guest-cflags` adds flags for diagnostic builds.
- Defines: `HALO_ARM64_GUEST` (both ABIs since 2026-12-25; before, the
  fork's `HALO_ANDROID_GUEST` was), `HALO_ARM32_GUEST` (armeabi-v7a only).
- Guest musl keeps AArch64's syscall numbers/structures
  (`guest/libc/arch/arm64_32`); the 32-bit host translates them
  (`host/host_syscall.c` `arm_passthrough`, `host/host_guest_syscalls.h`
  generated from the arch's syscall.h.in, static-asserted on arm64).
  Host compiled with `-D_FILE_OFFSET_BITS=64`.
- Import stubs: `tools/android_imports.py --arch arm` (`ldr pc` through the
  8-byte table). GL stubs: `tools/android_gl_stubs.py --arch arm` pass every
  argument unchanged (the 64-bit widening broke rendering on 32-bit).
- Host loader takes ELF32/EM_ARM; crash/sampler register dumps via macros in
  `host/host.h`.

## Bugs found and fixed (in order)

1. GL stubs widened GLsizeiptr / shader-source pointers for a 64-bit host:
   black screen. Fixed with `--arch arm`.
2. SIGBUS BUS_ADRALN: 32-bit ARM traps unaligned VLDR/VSTR/LDRD/STRD/LDM/STM.
   `host/host_alignment.c` emulates them in the SIGBUS handler (test:
   `tools/test_host_alignment.py`, 54 checks). Logs first fixup per site and a
   10 s summary of the busiest sites.
3. `char` is unsigned on ARM Linux; the game stores NONE (-1) in chars:
   crash in units animation. Fixed with `-fsigned-char`.
4. Black walls / black spots on characters: NORMPACKED3 unpack in
   `port/linux/src/nv2a_vsh.c` relied on `int(uint)` keeping bits; Mali-G310
   did not. Rewritten without the conversion (same results elsewhere).
   Worth offering upstream.

## Performance work (Slayer went from ~20-30 fps to median ~43 fps)

- Hot unaligned sites fixed at source with `HALO_UNALIGNED`
  (`halo_linux_prefix.h`): animation readers (`model_animations.c`,
  `points_interpolate`), network messages copied aligned in
  `network_distributed_handle_message`. Unaligned fixups are now ~0.
- Measured with simpleperf (app is `<profileable android:shell>`) and the new
  `debug.gl_profile` (32-bit only: per-GL-function calls/time every 120 frames;
  host import `host_gl_clock`, `guest/runtime/guest_gl_profile.c`).
  Main thread ~88% busy, about half of it inside the Mali driver.
- Biggest single cost: glBindFramebuffer ~130 us each, ~55/frame, from object
  shadows (3-4 target switches per shadow-casting object). New setting
  `display.object_shadows` (`port/linux/game/object_shadows.c`); default
  false on HALO_ARM32_GUEST, true elsewhere.
- Streaming vertex buffers 16 MB -> 8 MB on armv7 (saves 24 MB GPU memory).
- 32-bit app defaults (port_config.c, HALO_ARM32_GUEST): `display.vsync =
  false`, `display.max_fps = 30` (a steady 30 played better than 30-55 with
  dips), `display.object_shadows = false`. Every other build keeps upstream's.
  Video settings' V-SYNC / FRAME RATE LIMIT rows still change them.
- `debug.gpu_stats` now also logs shader link time and texture upload time.
- Other diagnostic settings added: `debug.gl_refresh_state` (removed 2026-12-25),
  `debug.halo.render_chip` system property (0-3, try another chip policy).

Remaining costs per busy frame: ~200-350 draws at ~14 us each, ~400
glUniform4fv, ~400 buffer writes; shader links of 50-90 ms on first use of an
effect. Memory: game process ~563 MB PSS, 343 MB of it GL (textures etc.).

## The optimisation branch (merged 2026-11-12)

Five changes from `claude/androidtv-optimizations`, each its own commit,
merged into `armeabi-v7a` after the user played a multiplayer match with
the branch's build on the Onn 4K Plus without problems (frame drops remain
with many players and explosions on screen, less often than before). Not
yet measured: fps against the previous release, ARMv7 against ARMv8
(`debug.halo.guest_image`), the second run's shader cache counts, and
whether the log's `processor:` line says ARMv8 on both boxes. Goal agreed
with the user: run on any 32-bit Android TV hardware, tuned for the Onn 4K
Pro and Onn 4K Plus (2026).

- Shader cache: `display.shader_cache`, the desktop's program cache on
  disk, now runs in the Android app, default true in the 32-bit app. First
  run links and stores each program; later runs load it
  (`shader_cache/<driver hash>.bin` under the save root). `debug.gpu_stats`
  logs "programs: N from the shader cache, M linked ...". To check: play a
  map twice with `debug.gpu_stats = true`; the second run should link
  almost nothing and lose the first-use stutters. If rendering is wrong,
  set `display.shader_cache = false` (and say so: the driver's binaries
  would not be trustworthy).
- Link-time optimisation of the guest: `configure.py --android-guest-lto`
  (`CI_ANDROID_GUEST_LTO`, set by the workflow's release build). About half
  the functions are inlined away. To check: fps and frame times against the
  last release in the same Slayer game with `display.max_fps = 0`; the
  log's unaligned fixup summary (inlining can make new unaligned sites: fix
  the busy ones with `HALO_UNALIGNED`); a campaign level and a network game
  for crashes (deeper inlining means larger stack frames). To build
  without it, remove `CI_ANDROID_GUEST_LTO` from the workflow.
- ARMv8 image: the app carries `halo_guest_armv8.elf` beside
  `halo_guest_armv7.elf` and the host starts it where the processor is
  ARMv8 (log: `processor: platform v8l ... ARMv8`, `guest image:
  halo_guest_armv8.elf`). Hardware divide and VRINT/VCVT rounding in line
  instead of ~600 calls to routines; `-mtune=cortex-a55`. To compare on the
  box: `adb shell setprop debug.halo.guest_image armv7`, restart, measure;
  `armv8`, restart, measure; `""` to go back. If the log says ARMv7 on the
  Onn boxes, send the `processor:` line (the detection needs widening).
  A network game between the two images (or with a PC) checks they stay in
  step.
- `memcpy`/`memmove` through NEON registers (both images,
  `guest_string.c`), tested on x86 against the C library.
- ARMv7 image only: `__builtin_rint` in line (`halo_linux_prefix.h`),
  tested bit for bit against `rint`.

Symbolizing: use the ELF the log's `guest image:` line names, from the same
build (the APK's assets).

## Profile of a script-heavy modded server (2026-11-12, build 112, Onn 4K Plus)

The user's simpleperf recording of a modded server's map that ran at 5-15
fps (not the usual frame drops). Symbolized against the release's
`halo_guest_armv8.elf` (the ARMv8 image was the one running: the log's
unaligned site 0010e04c is a VLDR there). Guest threads all show as
"Thread-2"; split them by thread id.

- Main thread 91% of a core: HaloScript's interpreter 45% (`hs_stack_allocate`
  11%, `hs_thread_main` 8%, `hs_evaluate` 7%: about a million stack
  allocations a second, the map's scripts), objects and units 13%,
  collision 9%, animation 4%, the renderer's own code 4%, the Mali driver
  7%, kernel 3%.
- The sound mixer's thread 14% of a core (`mix_voice`, `mix`), internet
  play's thread 6%. Neither is on the main thread.
- The log had ~1500 unaligned fixups a second at two VLDRs in
  `hs_evaluate_inequality`: a script's real numbers read from its thread's
  stack. Fixed at the source in the branch (`hs_stack_real` in
  `hs_runtime.c`, and the arguments' structures packed on 32-bit ARM in
  `hs.c`).

So on that map the simulation, not drawing, is the limit, and the
interpreter's cost per node (its checks on every stack allocation) is what
there is to gain; nothing in it says where a normal map's drops come from.
Wanted: the same recording on a stock map during the drops (many players,
grenades).

## Profiles of stock maps (2026-11-12, build 112): the frame drops are the sound mixer

Two 30 s recordings in normal network games, at the 30 fps limit.

- Main thread: about 50% of a core (Mali driver 26% of that, kernel 7%,
  `prepare_draw` 4%), and never over 84% in any 100 ms: it is not out of
  time.
- The mixer's thread (`mix_voice`): 36% and 52% of a core over the
  recordings, 76% at the 90th percentile of 100 ms windows and up to 93%.
  About 40% of it is the HRTF's filters (`audio.hrtf`, on by default since
  the main project's 176b10c5), 26% the 48-tap sinc resampler: the user's
  `config.toml` still says `audio.resampler = "sinc"`, the default before
  176b10c5 (a setting is written to the file with the default of the day it
  first appears, and later defaults do not replace it).
- The mix held `mixer_lock` for all of each 1024-frame mix and took it
  again at once, and the game's thread takes that lock for every sound
  call: with the mix busy 50-90% of the time, the game waited on it. That
  fits the drops coming with many players and explosions (many voices).

In the branch: everything but the mix takes the lock through `mixer_gate`,
which the mix passes before each turn, so a waiting game thread goes first;
and the 32-bit app's mix takes turns of 128 frames (`MIX_TURN_FRAMES`). The
sound itself is unchanged (the mixer's harness tests give the same results).
Not yet run on a device. On the box, also set `audio.resampler = "xbox"`
(the current default, an eight-tap low pass); `audio.hrtf = false` would
take another 40% off the mixer at the cost of the Xbox's 3D filters, and
should not be needed once the lock is fair.

Result on the box (the user's fourth recording, the branch's build): still
dips, and the recording caught one. For 1.5 s the mixer's thread was at
87-88% of a core while the main thread fell from ~70% to ~30% (its Mali
share from ~20% to ~5%): it was waiting, not working. The gate alone made
each of a frame's sound calls wait out a 128-frame turn (2.4 ms at that
load). Two more changes in the branch:

- the mix stays out while a burst of the game's calls lasts (it waits until
  none has passed the gate for 60 us, at most eight times a turn);
- `audio.hrtf` defaults to false in the 32-bit app (about 40% of the mixer).

The user's log also says `settings: cannot write .../config.toml` and
`menus: could not set audio.resampler`: the file was pushed with adb and
the app cannot write it, so it still says `sinc` and no setting changed in
the menus is kept. Fix on the box: pull a copy, delete the file with adb,
start the app (it writes a new one with today's defaults), set things again
in the menus. Settings added since (`audio.hrtf` among them) take their
default at every start there, so the new default applies at once.

The branch build's guest image could not be fetched here (Actions
artifacts come from a host the session's network does not allow), so that
recording's guest samples are unsymbolized; releases' assets can be.

If drops remain after this, record again: the next suspects are the Mali
driver's share of the main thread and the GL thread idea below.

## 8BitDo controller support: turn buttons (merged 2026-11-12, tested on the box)

The user plays with an 8BitDo Ultimate 2 over Bluetooth and wanted its
back paddles to turn quickly, without anything that would count as a cheat:
not a fixed or instant 180, but what the look stick held over does at a
high sensitivity. While a turn button is held the view turns at
`input.quick_turn_rate` degrees a second (400 in the 32-bit app, off
elsewhere, 720 at most), added to the stick's look in `player_control.c`
(`halo_linux_quick_turn`, `xinput_sdl.c`) before the stun and the magnetism,
which slow it as they slow the stick's. Local input only: nothing machines
must agree on.

The 8BitDo Ultimate 2's paddles over Bluetooth, as the user found on the
box: the left one is Android's BUTTON_Z (SDL's joystick button 18), the
right one BUTTON_C (17): the defaults in the Android app, with SDL's named
paddles. (The first guess, from SDL's mappings of the Ultimate 2C, had them
the other way round.) For another controller: with the turn on, the log
names each unnamed button the first time it is pressed (`gamepad: buttonN
pressed`); `input.quick_turn_left` and `input.quick_turn_right` take
`buttonN`. The host reads raw joystick buttons for the guest through
`host_sdl_gamepad_button` (0x100 + N).

## The sampler froze the app at 50 samples a second (build 121)

With `sample_seconds = 0.02` the user's app froze on the loading screen
(the whole box once) and on the main menu. The sampler's signal handler
called `host_low_owns` (which takes `memory_lock`) and `__android_log`:
harmless once a second, but at 50 Hz it soon interrupted a thread that held
one of those locks and then waited for it for ever. Build 121 with the
setting at 0 is build 119. Fixed in build 123:
the handler takes no lock (it copies registers and frames into a ring;
`host_low_owns_try` gives up when `memory_lock` is busy) and the sampler's
thread writes the log, leaving out a thread that has not moved ("same N"
lines count those). Lesson: check what a signal handler calls before
raising its rate.

## Issue 1: black screen on a Broadcom set-top box (fixed in build 125)

Technicolor UIW4059MIL (Broadcom BCM72180, VideoCore VI, OpenGL ES 3.1,
Android TV 10, Cortex-A72, 32-bit): the game runs and sounds, the screen is
black, but the picture shows during window animations. The reporter blamed
NEXUS's "downgraded to eUntrusted" line; every ordinary app gets that. The
likelier cause, from the code: SDL asks for a surface with alpha (the log's
"pixel format wanted SDL_PIXELFORMAT_RGBA8888"), the game keeps scratch
values in destination alpha, and the copy to the window takes them along
(`glBlitFramebuffer` of the colour buffer). Most displays ignore a
surface's alpha (the screenshot code says so); a Broadcom box composes its
graphics plane over its video plane by it, so the picture is see-through
except while Android composes the window itself for an animation. The web
build already asks for an opaque canvas for the same reason.

The app asks for no alpha on Android (`SDL_GL_ALPHA_SIZE` 0, so an RGBX
surface where the driver has one) and, where the window still has alpha
bits, sets them to 1 before each swap (`window_alpha_opaque`, `d3d8_gl.c`);
the log says which: `window: N bits of alpha`. Confirmed by the reporter
(0 bits there), no change on the Onn boxes.

The reporter then saw about 15 fps. Their log: `shader cache: off (the
driver keeps no program binaries)`, so first-use stutters every session;
and `render chip: ... family=0`, an unrecognised chip, so both
compatibility paths are on (geometry streamed every draw, CE textures
converted), which the Onn runs without. Suggested test, no build needed:
`adb shell setprop debug.halo.render_chip 3`. If it helps and draws
correctly, add the box to `android_chip.c` from its `getprop`.

Their tests (GitHub issue 23, 2026-11-15): with family 3 it draws correctly
and reaches 30 fps indoors, ~15 in complex open scenes, the same at 25%
resolution scaling (480x270), so the limit is not the GPU's pixels: most
likely the driver's cost per draw, or the vertices. The property does not
outlast a restart, so the box is recognised now (with the merge of
upstream's build 374): `host_render_policy_onn_googletv.h` gives "other" to
an unknown chip whose `ro.hardware` or `ro.board.platform` is exactly
`uiw4059mil` (this Android 10 box sets no `ro.soc.*`), and only then; the
onn boxes are Amlogic, "other" already. The fork's `debug.halo.render_chip`
override moved there too: inside `host_render_policy.c` it had broken
upstream's `tools/test_android_render_policy.py` (its stand-in log has no
`HOST_LOG_WARN`, and its property lookup knows four names), which passes
again. Not run on the box.

Also from the issue: `debug.sample_seconds = 0.1` crashes the game on that
box within minutes (SIGSEGV, the same address each time, r4 + 4), not
without it: most likely the sampler's signal stops a thread inside the VideoCore driver,
which does not survive it. Not looked into further (the onn boxes sample
safely). `debug.gl_profile = true`, which interrupts no thread, is the way
to see that box's driver time per GL call.

Their `debug.gl_profile` (release 374, 2026-11-16): recognised (family 3),
30 fps in quiet scenes with ~6 ms of GL a frame; in a busy one ~150 ms of GL
a frame, ~115 of it `host_gl_buffer_write` (some 410 writes of the vertex
mirror, 270 us each against 12 us in quiet scenes: the driver waits for the
GPU despite `GL_MAP_UNSYNCHRONIZED_BIT`, which Mali honours) and 15-18 ms
the end-of-frame `glCopyBufferSubData` of the visibility counters (a wait
for the GPU's frame). Draws are cheap (20-35 us). The user decided not to
tune for this driver (out of scope, Next steps). Ideas, if that changes: a
debug property choosing `glBufferSubData` or orphaning for those writes,
and one skipping the counters' copy, for the reporter to measure.

The same reporter could not move after the first cutscene: Android listed
four "gamepads" (`NexusIrHandler`, the IR receiver; `virtual-search`; their
PG-9021S, Amazon's Fire TV vendor 1949:0402; `virtual-remote`), SDL
recognised none (type 1, standard), so the main project's order gave
player 1 the IR receiver, and menus (any controller) worked until the game
began. `xinput_order_onn_googletv.h` puts the unrecognised gamepads with a
left stick before those without (the axis asked through
`host_sdl_gamepad_axis` from 0x100, as the turn buttons' 0x100 buttons, the
guest's SDL having no `SDL_GamepadHasAxis`), and logs the players. It could
happen on an onn box too, with a controller SDL does not know. Not run on a
box.

## 2026-11-15: the fork's name, versions, and a workflow that looks after itself

Pull requests 9-15 of the renamed repository; what to do when the workflow
asks is in [onn_googletv_runbook.md](onn_googletv_runbook.md).

- Name: the project is "OpenCE Onn GoogleTV", the repository
  `OpenCE-Onn-GoogleTV`, the workflow `onn-googletv.yml`, these notes
  `onn_googletv_handoff.md`. The README kept upstream's layout at first
  (title, badge, download row; superseded later that night by the fork's own
  front page, below), and the hardware section's notes (about 30 fps in small
  multiplayer matches with dips; high player counts and modded co-op may not
  be playable; older onn and other 32-bit boxes untested).
- Versions: `tools/onn_googletv_version.sh`. A release that merges
  upstream's build N is named N (365); the fork's own releases after it on
  that base N.1, N.2. The internal number (version code, `build-<n>` tag,
  what the updater compares) is N * 100 + revision, the first release on a
  base being revision 1 (365 is 36501, 365.1 is 36502, 365.5 is 36506; 99
  releases a base at most); it must only
  rise, since Android installs no lower version code. Older releases were
  101-127 and 359.1/359.2 (the first scheme).
- Sync: upstream's newest release tag, not the tip of main, so the
  versions name exactly what they hold; every six hours at first, every
  hour since (below).
- Archives: `opence-onn-googletv-release.zip` / `-debug.zip`
  (`HALO_RELEASE_ASSET_PREFIX` in `build.gradle` and `Updater.java`,
  defaulting to upstream's `halo-android`). The old-named copies were dropped
  after 365.1 (both boxes had updated; the Broadcom reporter's box, if still
  on 125, needs one manual install).
- Signing: the build job has no secret; the sign job (no checkout) signs
  with apksigner and checks the certificate. The secrets are fork-named
  (upstream's `build.yml` reads `ANDROID_KEYSTORE_*`, and any upstream
  workflow arriving with a merge would be active here); the old ones were
  deleted. Two traps found on the way: a failing check hid apksigner's
  message, and build tools 37 (the runner's) word signer lines "V3.0 Signer:
  certificate SHA-256 digest:" where 35/36 wrote "Signer #1 certificate
  SHA-256 digest:"; the check now reads any digest line.
- Self-maintenance (pull request 15): a commit without a release is built
  again by the sync, twice at most; a keepalive note after 45 days without
  a commit (GitHub disables schedules after 60); an issue two weeks before
  the sync token expires (GitHub's `github-authentication-token-expiration`
  response header); toolchain retries and a fallback to the runner's clang;
  the rollback input (rebuild an earlier release's commit as the next
  number; refused before 359.1); `tools/test_host_alignment.py` in every
  build.
- Later the same day (the audit for unattended running): the retry now
  counts every run that built and did not succeed (a time limit too), opens
  the issue "The build of armeabi-v7a keeps failing" after three (the
  sync's own builds mail nobody), tries once a day from then on (a long
  outage of musl.libc.org or SDL's repository still ends in a release) and
  closes the issue when a release appears; and the sync disables any
  workflow other than its own that is active (a new or renamed one of
  upstream's would run here from the merge on), stopping its runs.
  The workflow's actions moved to their Node 24 versions (checkout v6,
  cache v5, upload-artifact v6, download-artifact v7): Node 20 left the
  runners in September 2026, and the v4 ones ran only because the runner
  forces them onto Node 24, with a warning (upstream's own workflows are
  still at v4). Checked for the audit and left as they are: the NDK, platform 35 and build tools are the runner's, as for
  upstream's own build, which meets a change of them first; GitHub ran the
  old daily schedule 7 to 9 hours late, so a sync can come hours after its
  time.
- Decided: nothing is offered upstream (the user prefers not to send fixes
  whose need for the 64-bit app is unproven). What the workflow cannot fix:
  a conflicting merge, a release that does not build here, a release that
  builds but misbehaves on the boxes (roll back), and the token's renewal.

## 2026-11-15: the main project's documents left as they are

Pull request 16.

The main project edits its documents constantly (its `port/linux/README.md`
383 times in 60 days, its settings table above all), and the fork's rows in
them were each within a few lines of its edits 11 to 21 times: a merge
conflict waiting to happen. `AGENTS.md`, `port/android/README.md` and
`port/linux/README.md` are now exactly the main project's; what the fork
had added (the 32-bit app's section, its settings and defaults, its build
options) is in `docs/onn_googletv_android.md`, and the rules for Claude
sessions in `CLAUDE.md` (kept short, as every session reads it whole; these
notes are read when needed). `README.md` kept the fork's lines at first; it is
now the main project's too (below).

## 2026-11-15: the fork's code in files of its own

Pull request 17 (release 365.4, tested on the boxes). Where the fork's
changes sat in the main project's busiest files, they moved to files only
the fork has, leaving the smallest hooks:

- The mixer's lock (`dsound_onn_googletv.inl`): `dsound_sdl.c` includes it
  after `mixer_lock`, and its macro takes every
  `pthread_mutex_lock(&mixer_lock)` there through the gate, so the main
  project's lock calls are back as they were (34 edits -> 5). The mix's
  own call is `mixer_take_to_mix()`. A copy of `dsound_sdl.c` without the
  file (the harness's tests) falls back to the plain lock
  (`__has_include`).
- The turn buttons (`xinput_onn_googletv.c`): `xinput_sdl.c` only gives
  `halo_port_gamepad(port)`.
- The settings (`port_config_onn_googletv.h`): the 32-bit defaults
  (`VSYNC_DEFAULT` and the like), and the fork's own settings, the last
  entries of `port_config.c`'s table (`ONN_GOOGLETV_CONFIG_SETTINGS`;
  `config_default_text` writes each in its section wherever it is listed).
  `port_config.c` keeps one-word swaps of four defaults and the include
  (97 changed lines -> 8).

Left where they are: the renderer's (`d3d8_gl.c`: the shader cache's
gating, the opaque window) and `tools/android_build.py`'s (the two guest
images, LTO), both woven through the main project's code; and the 32-bit
port itself, in files the main project seldom edits.

## 2026-12-25: fewer lines of the main project's changed

- **`HALO_ARM64_GUEST` is defined for the 32-bit guest too.** The main
  project writes it for "Android's guest", and the fork changed each of those
  conditions (some 30, in files the main project edits daily) to a macro of
  its own; new ones broke the build or, as the sound channels, silently gave
  the 32-bit app the desktop's version. Those lines are the main project's
  again, and new ones hold here as they come. What is about AArch64 itself
  excepts `HALO_ARM32_GUEST`: `stack_walk_windows.c`'s frame records,
  `msvc_crt.c`'s registers, `guest_start.c`'s section. If the 32-bit app
  alone fails after a merge, look for a new condition of that kind first.
  The sync's look for 64-bit only code is gone with its reason.
- `d3d8_gl.c`: the shader cache's start is in the fork's own block, and
  `debug.gl_refresh_state` (a diagnosis for other boxes' drivers) is gone.
- `host_gl_clock` is in a file of the fork's; `host_gl.c` is the main
  project's.

## 2026-12-25: builds 688 and 695

- `d3d8_gl.c` conflicted: the main project moved `STREAM_BUFFER_RING` out of
  the block the fork's 8 MB vertex buffers were written into. The fork's size
  is now a block of its own after the main project's, which stays as it is.
- `map_repository.c` and `port_mods.c` (Community Maps, the mods' pictures)
  used the C library's files for `HALO_ARM64_GUEST` alone, and SDL's, which
  the guest does not have, otherwise. Now `HALO_ANDROID_GUEST`.
- New and off by default: `display.surface_bloom`, `display.kill_feed`.

## 2026-12-24: a review for speed (sound channels, shader preload, audio priority)

None of this has been measured on a box yet. To compare, play the same busy
match on the last release and on this one.

- **Sound channels.** From build-435 to 644 the 32-bit app had the
  desktop's sound channels (252 at once, not Android's 167): the main
  project's condition was `HALO_ARM64_GUEST`. Now `HALO_ANDROID_GUEST`, as
  its neighbours in `halo_port_capacity.h`.
  `tools/test_onn_googletv_capacity.py` compares the two guests' capacities,
  and the sync opens an issue for new conditions of that kind.
- **Shader preload.** The main project's `program_cache_map_loaded` now runs
  here as it is, over three SDL functions of the fork's
  (`guest_sdl_onn_googletv.c`). To check: the log's `shader cache: ...
  programs loaded` line on a map's second game, its milliseconds, and the
  memory (`dumpsys meminfo`). The cache is compiled into the 32-bit app
  only, no longer the 64-bit one (where it was off).
- **Audio priority.** The mixing thread runs at -16
  (`host_audio_onn_googletv.h`).
- **Removed.** `-mtune=cortex-a55`, which clang 18 and 22 ignore for 32-bit
  ARM (the same code, `target-cpu` generic); `-mcpu=cortex-a55` gave no gain
  in llvm-mca's estimate, and allows instructions ARMv8.0 lacks. And the
  link and texture upload times of `debug.gpu_stats`, which conflicted in
  builds 500 and 567: `debug.gl_profile` has the driver's part of both.
- **Already done by the compiler.** Next steps' hard-float item: with LTO the
  game's own functions already pass floats in floating-point registers.
- **Next,** with numbers from `debug.gl_profile` first: persistently mapped
  stream buffers (`GL_EXT_buffer_storage`) in place of a map and an unmap
  for each write; the 30 fps limit's clock against the display's refresh.

## 2026-12-20: build-633, and the third-party cache's key

The 616 release's first build failed: musl.libc.org did not answer, and
the workflow's cache of `build/android/third_party` missed, because its key
hashed all of `tools/android_build.py`, which nearly every merge changes
(a branch's cache is its own, so a branch build's cache does not reach
`armeabi-v7a`). The key is now the file's four pins (`MUSL_VERSION`,
`MUSL_SHA256`, `SDL_TAG`, `SDL_COMMIT`) and the SDL patch. build-633 also
fetches musl from mirrors when musl.libc.org is down. If the main project
renames those pins, the key falls back to the patch alone: update the
workflow's grep.

build-633's one conflict was in `gl_initialize`: the main project's
`modern_shadows_set_renderer` (desktop only) beside the fork's
`debug.gl_profile` and the cache's `HALO_PROGRAM_CACHE` gate.

## 2026-12-18: build-616 (libopence.so, opence_guest.elf)

The sync could not merge build-616. Its d16b99f1 renames the Android app's
files: the host library `libmain.so` is `libopence.so` (the Java side loads
`opence`), the arm64 guest image `halo_guest.elf` is `opence_guest.elf`,
Gradle takes them from `build/android/opence/jniLibs` and
`build/android/opence/assets`, and the app's name is "OpenCE". Merged by
hand:

- `tools/android_build.py`: the fork's per-ABI build makes `libopence.so`
  under `opence/jniLibs/<abi>`, and stages its images and the shared assets
  (brokers, notices, the voice pack) under `opence/assets`; the arm64
  image is `opence_guest.elf`.
- The 32-bit images keep their names (`halo_guest_armv7.elf`,
  `halo_guest_armv8.elf`): the workflow checks the APK for them, and these
  notes name them for symbolizing.
- `host_main.c`, `host_memory.c`, `host_loader.c`: the fork's choice of
  image, with `opence_guest.elf` for arm64.
- `stack_walk_windows.c`: the main project's comment, with the fork's
  32-bit guest in its condition.
- Outside the conflicts: `build.gradle`'s ABI detection looks for
  `opence/jniLibs/<abi>/libopence.so`, and the workflow's "Check the apps"
  step for `lib/armeabi-v7a/libopence.so` in `OpenCE.apk` (`ci_build.py`
  now names the APK it collects into `dist/halo-android-<config>/` so, in
  place of `app-release.apk`; the sign step's `dist/*/*.apk` and the
  updater, which takes any `.apk` in the zip, need no change).

## 2026-12-14: build-567 (the updater's release names, background links)

The sync could not merge build-567. Merged by hand:

- `Updater.java`: the main project now reads the release's title as well
  as its tag (`Release`), and names it in the dialogs. Its code is taken,
  with the fork's three hooks (`HALO_UPDATE_REPOSITORY`,
  `HALO_RELEASE_ASSET_PREFIX`), and one more: a title that is the fork's
  players' number (`534`, `534.1`) is shown as "OpenCE 534", matching
  "You are running OpenCE " + `VERSION_NAME`. Without it the boxes would
  read "OpenCE build 53401".
- `build.gradle`: the main project's `versionName` now reads
  `HALO_BUILD_VERSION` (its release workflow's version, which its
  `linux_build.py` also puts in the game); the fork's line, which reads
  `HALO_VERSION_NAME` from the fork's workflow, is kept.
- `d3d8_gl.c`: the main project checks a link in `program_finish_link`, and
  can leave a shadow program's link to finish later (`pending`, desktop
  only). `program_finish_link` is `HALO_PROGRAM_CACHE`, as the cache it
  stores to, and the fork's link timing now ends after it.
- `sdl_platform.c`: the main project's Windows IME hint, with the fork's
  `HALO_ANDROID_GUEST` (either guest) in place of `HALO_ARM64_GUEST`.

## 2026-12-08: build-500 (deferred shaders, map preloading)

The sync could not merge build-486 or build-500. Merged build-500 by hand:

- `host_syscall.c`: the main project now answers `clock_gettime` from
  bionic's vDSO, as the fork did; its code is taken, with the fork's
  `GUEST_SYS_*` names, and `clock_getres` calls `clock_getres` (the number
  is the guest's, not this host's, so `syscall(number)` cannot be used).
- `d3d8_gl.c`: the main project compiles shaders when a program first needs
  them (`shader_compiled`), shares a program between pairs of the same GLSL,
  and loads each map's cached programs as it loads. The cache block is
  `HALO_PROGRAM_CACHE` again (so the Android app keeps its cache) and the
  fork's link timing stays; the map preloading
  (`program_cache_preload_shared`, `program_cache_map_loaded`) stays
  desktop-only, as the main project has it, since the Android guests'
  runtimes have no `SDL_GlobDirectory` or SDL counters. A box's programs
  still load from the cache at their first draw. Turning the preloading on
  for the boxes would need those in `guest/runtime`, and testing on a box.
- `xbox_textures.c`: the fork's upload timing around the main project's new
  opaque check.
- `tools/android_build.py`: the main project's `GAME_FLAGS`, with the
  fork's LTO and guest flags; the talking timer's voice pack and its notice
  staged once for all ABIs, beside `brokers.txt`.
- `gl.h` (merged cleanly, then failed to build): the main project lists
  `glDeleteProgram` among the GLES functions now, so the fork's
  `GL_ANDROID_FUNCTIONS` keeps only the three program-binary functions.
  When the main project adds a GL function the fork also lists, drop the
  fork's.

Known before this merge too: `tools/test_android_ce_texture_cache.py` and
`tools/test_android_frame_fences.py` fail here (their stand-ins have the
main project's one-argument `xgpu_statistics_texture_upload`, and no
`<time.h>` for the fork's timing). The workflow does not run them.

## 2026-12-02: the main project reads compressed animations through memcpy

The sync's merge of build-435 (152 commits) conflicted in
`source/models/model_animations.c`: the main project's a28d2a2c fixed the
same 32-bit ARM unaligned reads as the fork, on the same line, its own way
(`animation_real`, `animation_vector2d`, `animation_point3d`: memcpy). The
merge takes the main project's text there and in all of
`animation_get_keyframe_translation`, which the main project now covers
whole, so the fork's `animation_unaligned_*` types remain only where it
reads what the main project does not (the uncompressed frame data, the
overlays and aiming screens, `quaternion_decompress_8byte`). Its
`render_objects.c` fix (the unset shadow radius) touched no line of the
fork's.

The main project tests a 32-bit ARM build now. When a later release covers
more of what the fork changed for 32-bit ARM, take the main project's text
in the merge and drop the fork's version: every line left the same as the
main project's is one that cannot conflict.

## 2026-11-15: the fork's own front page

Pull requests 18 and 19. The repository's front page is
`.github/README.md`, which GitHub shows in
place of the root `README.md`. It is the fork's own: its title, its download
badge only, the main project's first sentence (linking the main project) and
a paragraph on the fork, the first paragraph on the game data, the hardware
section, a download table of the fork's release only (with notes on the
debug build, the app's updates and the last five releases), and the credits
(saying the fork is a fork of OpenCE, then the main project's credits),
licence and disclaimer. The main project's badges, screenshot, other
platforms' downloads and sections on multiplayer, maps, mods, graphics,
building and development are left out (the root `README.md` still has them).
The root `README.md` is the main project's exactly, so no merge of it can
conflict. The front page's relative links start from `.github/`
(`../docs/...`).

## 2026-11-15: the releases of the night, and no `main` branch

| Release | `build-<n>` | From | What changed for the app |
| --- | --- | --- | --- |
| 365 | 36501 | the sync's merge of upstream build 365 | upstream's 8 commits |
| 365.1 | 36502 | pull request 13 | none (the separate sign job; first app it signed) |
| 365.2 | 36503 | pull request 14 | none (only the two archives' new names) |
| 365.3 | 36504 | pull request 15 | none (the workflow's self-maintenance) |
| 365.4 | 36505 | pull request 17 | the fork's code moved to its own files (same behaviour) |
| 365.5 | 36506 | pull request 19 | none (a comment in the workflow; documents) |

Before these, pull requests 11 (the renamed files) and 12 (the versions
matching upstream's) each built a release in the numbering of the time;
the Releases page no longer has them, as it keeps five. Pull requests 10,
16 and 18 changed only Markdown and built nothing.
Both boxes updated themselves through these; the user tested 365.4 on them
and it works. 365.5 is the same app code as 365.4 and was not run on a box.

The fork's `main` branch was deleted (by the user): it was described as a
mirror of upstream, but nothing ever updated it (it was 126 commits behind
build 365), and the sync fetches upstream's release tags from upstream
itself. `armeabi-v7a` is the only long-lived branch; compare against
upstream's own repository and its `build-<n>` tags. Every `claude/` branch
of the night was merged (or, for pull request 9, superseded by the user's
own rename) and the user deletes them on GitHub, which refuses Claude
sessions' branch deletions.

## 2026-11-15: the sync every hour

The sync ran every six hours; it now runs every hour (`17 * * * *`), so the
boxes follow a release of upstream that raises the network version within
about an hour (plus the build's ~5 minutes, and the app's restart: its
updater asks at start-up), not up to six. Upstream's network version moved
14 times from 19 October to 12 November (31 -> 44), reaching players with
its releases (one to three a day then; 44 came with build 355). A box of
another version sees those games at the bottom of the server browser and
cannot join them. A sync that finds nothing takes ~20 seconds and the
repository is public, so the hourly runs cost nothing; builds start only
for new releases. GitHub's schedule is best-effort (it skipped the 06:17
sync of 2026-11-15 and ran the old daily one hours late): hourly, a missed
run costs an hour.

So that hourly runs do not mail every hour: a conflicting merge, or a push
GitHub's token refuses, fails the run (GitHub's mail) and opens its issue
the first time only; while the issue is open the later syncs warn and
succeed, and a sync that has upstream's newest release closes the issues.
The retry of an unbuilt commit (three tries, then once a day) and the other
issues (the token, the failing build) were already once each.

## Next steps

Out of scope (decided 2026-11-13): busy co-op games with many players (the
client simulates every character's movement: the main project's design),
and controller rumble over Bluetooth (Android exposes no vibrator for the
8BitDo Ultimate 2 in DInput mode). Decided 2026-11-16: the performance of
boxes other than the onn ones (the Technicolor UIW4059MIL: its driver
stalls on vertex buffer writes, below).

1. Choose what is next from a fresh profile of a campaign level or a
   standard multiplayer game, not from guesses.
2. A GL thread: the main thread is ~88% busy and about half of that is
   inside the Mali driver, while three of the four cores idle. Queuing the
   frame's GL calls (the guest's generated entry points, `guest_gl.c`) to a
   second thread would move the driver's time off the game's thread. The
   largest possible gain left, and the largest change: calls that return
   values must wait, and pointer arguments must be copied. Worth a design
   pass before any code.
3. DXT3/DXT5 -> ASTC (DXT1 already goes to ASTC: `display.dxt1_astc`):
   biggest memory win.
4. Merge consecutive small "immediate" draws (HUD/effects, 100-150/frame).
5. Optional: batch object shadows into one atlas to bring shadows back cheaply.
6. Smaller compiler-level items, each to be measured: release images
   without frame pointers (r11 back as a register; crash reports and the
   sampler would lose their call chains), `floorf`/`ceilf` in line in the
   ARMv7 image (139 calls left), the hard-float convention inside the guest
   (needs the compiler runtime rebuilt: lld refuses to mix it with the
   NDK's softfp libgcc).
7. Prelinking the programs at map load, for the first run's stutters (the
   shader cache covers later runs).
Multiplayer rule: change nothing in the simulation or network messages; keep
`HALO_PORT_NETWORK_VERSION` as upstream's.

## Builds and releases

- CI: `.github/workflows/onn-googletv.yml` (`androidtv.yml` until 2026-11-15). Push to `armeabi-v7a` -> clang 22
  (apt.llvm.org) + PGO (`pgo/halo_linux.profdata`), release `build-<base*100+revision>`, titled
  `<base>`, then `<base>.<n>` (`tools/onn_googletv_version.sh`: base the main
  project's newest release in the build; 365 is OpenCE build 365 merged,
  365.1 and on the fork's own releases after it; up to 359 the older
  359.1, 359.2 naming)
  with `opence-onn-googletv-release.zip` and `-debug.zip`
  (`HALO_RELEASE_ASSET_PREFIX`; until 365.1 also as `halo-android-*.zip`,
  the names the updater of builds 127 and before asks for: those apps no
  longer update by themselves, adb install -r once),
  latest, last five kept. Every hour (at :17, as GitHub's schedule allows) the
  sync merges upstream's newest release (its highest `build-<n>` tag, not
  the tip of main), so each sync's release is exactly `<n>` (issue on
  conflict). Upstream's Build and Server
  image workflows are disabled in the fork. Secrets (named for the fork, so
  that no workflow of upstream's that arrives with a merge reads them):
  `OPENCE_ONN_GOOGLETV_KEYSTORE_BASE64`, `OPENCE_ONN_GOOGLETV_KEYSTORE_PASSWORD`,
  optional `OPENCE_ONN_GOOGLETV_SYNC_TOKEN` (fine-grained PAT, Contents +
  Workflows write) for merges that touch workflows; a refused (expired) one
  opens an issue and the sync falls back to GitHub's token. The build job
  runs the repository's code with no secret (Gradle's debug key); the sign
  job, with no checkout, re-signs the APKs with the key (apksigner) and
  refuses any key whose certificate is not SHA-256 `dc9787ca...2fec58`
  (`KEY_CERTIFICATE_SHA256`), then publishes. The guest's clang is
  `PROFILE_LLVM_MAJOR` of `tools/linux_build.py`, upstream's profiles' own.
- Repository: `murderbymodem/OpenCE-Onn-GoogleTV` (renamed from
  OpenCE-AndroidTV; GitHub redirects the old name, the API too, and the
  updater follows redirects). Default and only long-lived branch `armeabi-v7a`
  (the fork's `main`, a copy of upstream's that nothing updated, was deleted
  on 2026-11-15: the sync fetches upstream itself); Pages off; issues on (the workflow opens them:
  conflicts, the sync token). Upstream's `build.yml` and `server-image.yml`
  stay in the tree (so merges do not conflict) but are disabled in the
  Actions settings: never enable them. Auto-update verified on both boxes
  (build 14 -> CI build; build 125/127 -> 359.1; 365 -> 365.1, the first app
  signed by the separate sign job).
- The updater (`Updater.java`) checks `BuildConfig.HALO_UPDATE_REPOSITORY`
  (HALO_UPDATE_REPOSITORY, else GITHUB_REPOSITORY, else upstream).
- Signing key: the user holds it (the keystore, its base64 and password;
  alias `halo`, certificate SHA-256 `dc9787ca36279161fbcfdb2a5042afbc7427a37945b4ef0657554b9a222fec58`); the
  workflow has it as the `OPENCE_ONN_GOOGLETV_KEYSTORE_BASE64` and
  `OPENCE_ONN_GOOGLETV_KEYSTORE_PASSWORD` secrets. Never commit it, and never make a new
  one: an app signed with another key does not install over this one, and
  uninstalling first deletes its game data. Builds 1-14 were made by hand
  with this key; the workflow's were 101-127 (as androidtv.yml), then 35901
  (359.1) on as onn-googletv.yml.
- Local build (cloud session): Android SDK in `~/android-sdk`, NDK 29
  (`ANDROID_NDK_HOME` pinned to 29; NDK 30 also installed, its clang is 21).
  PGO needs clang 22, not available locally:
  `CI_ANDROID_ABIS=armeabi-v7a HALO_BUILD_NUMBER=<n> HALO_ANDROID_KEYSTORE=...
  HALO_ANDROID_KEYSTORE_PASSWORD=... python3 tools/ci_build.py android release`.
  `tools/ci_build.py` also takes `CI_ANDROID_GUEST_CC`.

## Testing on the box (commands for the user, Windows PowerShell)

- Install: `adb install -r <apk>`
- Settings: `adb pull /sdcard/Android/data/com.halo.decomp/files/config.toml`,
  edit existing keys (duplicates are skipped), `adb push` it back, restart.
- Logs: `adb logcat -c`, play, `adb logcat -d -s halo > halo.txt`;
  crash: `adb logcat -d -s halo DEBUG libc crash_dump32 AndroidRuntime > crash.txt`.
  PowerShell may write UTF-16 (convert with iconv before reading).
- Screenshot: `adb shell screencap -p /sdcard/spots.png` then `adb pull`
  (`exec-out ... >` corrupts the PNG in PowerShell).
- Memory: `adb shell dumpsys meminfo com.halo.decomp:game` (the game process).
- Profile: `adb shell simpleperf record --app com.halo.decomp -e cpu-clock -f 1000
  --duration 30 -o /data/local/tmp/perf.data`, pull, zip before uploading.
  Guest samples show as "unknown" with absolute addresses: symbolize against
  the matching `halo_guest_armv7.elf` (extract from the APK's assets).
