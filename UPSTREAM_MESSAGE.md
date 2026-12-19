# Follow-up PR draft

This follow-up extends the live mapping and display changes already in the local baseline. The desktop QtScrcpy fork and its QtScrcpyCore submodule have separate review histories. The full implementation map and verification notes are in [the change inventory](docs/UpstreamChanges.md).

- Add a shared startup mode for mirrored or control-only sessions over USB and Wi-Fi, with optional session restoration after transport loss.
- Add the Android companion editor with authenticated keymap exchange, independent headless map selection, and a **No keymap** option.
- Keep the game pointer at the same coordinates when opening or closing the editor. Preserve eligible held joystick input while switching pointer modes, add explicit typing control, and support Unicode through Android clipboard paste.
- Refine desktop editor placement, protect Space from toolbar activation, preserve maximization across Windows fullscreen transitions, and keep the phone's editor and typing controls together.
- Expand sensor privacy handling with a verified readback and retain the tested Redmi Note 9S fallback. Compatibility depends on Android build and shell permissions.

Windows and Android 0.27 builds and the Core input test passed locally. Visual behavior and cross-device compatibility still need live verification. Review Core changes in the submodule repository before updating the desktop submodule pointer.

---

## Earlier review draft and historical change notes

# QtScrcpy input mapping and display improvements

This working change adds optional hold-to-sprint, a live key-map editor in the phone window, mapping/profile persistence, connection diagnostics, Arabic UI support, and interface refinements. Existing JSON mappings and ordinary mouse/keyboard control remain supported.

## Main changes

- **QtScrcpyCore:** adds shared joystick geometry and optional sprint on an existing joystick mapping. Direction changes and Shift share one touch, diagonals retain the selected radius, and releasing/reloading/deactivating a map clears held input. It also adds optional physical key-position matching, preserves normal input behavior, corrects touch pressure on DOWN/MOVE/UP, and handles mouse-look motion at display edges.
- **Live editor:** opens over the phone preview with an animated right-side property panel. Users can create, name, select, edit, refresh, and save multiple maps; choose **No mapping**; drag supported controls onto the preview; bind keys by double-click; delete a marker; and place an ordinary tap on empty preview space. Existing JSON fields are retained where possible.
- **Persistence and appearance:** remembers the last map choice, including **No mapping**, marker visibility/opacity preferences, and per-phone window opacity. Adds Arabic to the language selector and a saved Light/Dark application theme. The display toolbar now keeps its actions in one compact vertical sequence.
- **Connection workflow:** reports USB server and channel startup stages, cleans incomplete sessions, and keeps the existing Reverse-to-Forward fallback. Selecting a phone that already has an active session now raises its existing mirror window instead of attempting a second `connectDevice` call. The USB button checks for the selected active phone before stopping sessions, so reconnecting the same phone no longer tears down and recreates its working mirror; a new or different USB target retains the existing startup flow. Wireless pairing and service discovery are asynchronous and do not restart the shared ADB server.
- **Main-window organization:** groups connection, diagnostics, and audio controls into task-focused views while retaining existing connection modes and actions. Advanced display controls remain available.
- **Encoder presets:** adds descriptive encoder presets and a MediaTek-only notice for the relevant options.

## Compatibility and review

The existing key-map JSON format remains the interchange format. Existing profiles keep their sprint and physical-key settings; **No mapping** leaves ordinary control available. The app editor and QtScrcpyCore are separate Git repositories: review the Core changes separately, then update the app's submodule pointer to the accepted Core revision. No ScrcpyKeyMapper source or runtime dependency is added.

### Touch regions and disconnect status

- Add optional touch regions to mapped taps and to mouse and free look. For a saved circular region, the app records the short side of the editor video in `touchReferenceShortSide`. The editor and Core use the same marker size calculation so reopening or resizing the display preserves the outlined proportion. The Core checks the actual pixel after integer rounding. The optional `touchArea` stores mouse-look width and height relative to the video and bounds the start of a contact.
- Fire is serialized as a regular `KMT_CLICK` with `fire` and `fireMotion` flags. It defaults to LeftButton when available. During a hold, the Core can emit small moves on the same pointer. Turning off movement fixes the contact at the sampled start. The editor explains the possible effect on aim and dragging.
- The optional `randomTouch` flag enables tap sampling, a randomized free-look contact, or the joystick path variation on their respective controls. The joystick samples a start near the center, varies the direction by up to approximately six degrees and samples a walk endpoint near the inside of the ring. Sprint samples slightly beyond the sprint handle center where the frame permits. It retains the configured reach in the intended direction before clipping to the frame.
- Place the gameplay label preference immediately below the Windows physical-key option in mapping properties. Labels default on for users without a stored preference. New Windows maps enable physical keys. New touch controls enable their corresponding randomization options. Existing maps retain explicit settings and the prior behavior of omitted options.
- Track displayed sessions by serial. Disconnecting the device named in the connection status now reports the remaining mirror or returns to the ready state. A delayed Windows mirror show validates that the session still owns the window before updating the status.

- Add a slider and wheel resizing for selected markers, using the existing 50–200% scale and JSON field. The numeric input stays synchronized with both. Place the selected marker's delete button outside its bounds, with a fallback side near a canvas edge. If there is no safe space, the properties panel still offers Remove.

- Keep keyboard focus on the mirror when toolbar buttons are clicked, while preserving Tab navigation. Clicking the video restores focus to the mirror so Space can reach mapped jump input. The Core test exercises Space with physical positions enabled, key repeat, and deactivation and reactivation.

### USB recovery and device sensor privacy

- Add the opt-in **Reopen mirror after USB reconnect** option under Start Config. Recover within 30 seconds when the same serial is ready over USB after an observed loss or a change in transport ID. If ADB omits the USB path from its device listing, independently confirm the serial with the USB-only selector when one USB device is attached. A manual mirror close, Stop, or Stop All cancels recovery. A video socket failure on the original USB transport stays disconnected. Recovery opens a new session with the prior capture settings and leaves one-time app launch disabled.
- Place **Reopen mirror after USB reconnect** in the existing Start Config checkbox grid.
- The **Sensor privacy** panel submits the device-specific Binder transaction 8 explicitly for the selected phone. Argument 1 enables privacy blocking and argument 0 releases it on the reported firmware. The Check status button uses `dumpsys sensor_privacy`. Readback also follows accepted write commands. The parser reads the aggregate `is_enabled` for each user, ignores individual-sensor entries, and reports mixed results. An unreadable or denied dump remains unverified. On Android 12, builds can assign a different operation to the same transaction number. The app limits this private write path to the tested Redmi device family (curtana) and SDK 31. The read-only check is available on other devices and uses the explicit global SensorService line when the privacy manager does not report the state.


### Editor follow-up

- Draw the selected control's delete glyph with two strokes and prefer the upper-right side of its visible marker. Anchor the mouse-look control's delete button to its icon. Keep the existing edge and crowding fallbacks.
- Show horizontal, vertical, or diagonal resize cursors on mouse-look rectangle handles, and a move cursor inside. Hover and drag use the same hit test.
- Fade the map launcher to 55% opacity after three idle seconds and restore its full opacity on hover. Localize both buttons on the discard confirmation through the application's translation catalogs.

- Keep the randomized mouse-look icon at 40 logical pixels and constrain each side of its rectangle to at least 80 logical pixels where the video size allows, using the same geometry in the editor and Core. The rectangle stays inside the video even if the original center was near the edge.
- Move the delete glyph closer to its selected marker, and confirm removal from the overlay or properties panel. Cancel is the localized default.

- Load the saved mapping with ordinary pointer input on startup. Users enter gameplay with the mapping switch binding. New mappings use a standalone Ctrl tap and existing bindings are retained.
- Preserve existing eye size until an independent free-look scale is set or the main marker is resized. Store the independent scale in the eye's `editorVisual`, and use it for the randomized touch radius.
- Keep the delete button clear of the marker's clickable shape while moving it closer to the upper corner. A second blank-canvas click selects the unbound control for recording instead of adding another tap.

- Use Windows Raw Input for mouse look while the mirror owns cursor capture. Batch relative movement over 4 ms, preserve button ordering, and forward the same deltas to active group mappings. Absolute input keeps the movement that reaches the window edge and accounts for the subsequent cursor warp.
- Carry a large look delta across multiple touch swipes, starting each continuation within the configured look area when available. Free look keeps its single touch held, since releasing it can snap the game camera back.

- Resolve the Windows audio helper from the application directory and retain its exit status before opening the playback socket. This allows the Audio tab to start from a launcher or another working directory.

### sndcpy startup and buffering

- Start the bundled sndcpy helper asynchronously. Installation no longer blocks the Qt event loop, and the install button only installs the APK. The helper validates the selected ADB device and reports Android activity launch failures. The playback client waits for its first complete PCM frame and retries early socket closures for up to eight seconds.
- Restore the 150 ms Qt playback buffer request after stuttering with the 40 ms request. Cap the pending PCM queue at about 100 ms after giving the output device a chance to consume the incoming data. Preserve partial sample frames when trimming stale audio. On Qt 5 for Windows, combine short reads into playback periods and wait for two periods when the device is idle to give playback a small reserve. Video and sndcpy use separate streams.

### Audio when opening a mirror

- Add a saved **Audio mode** under Start Config with **No audio**, **Play on computer**, and **Play on computer and mute phone**. The default is **No audio** so existing users can keep starting audio manually from the Audio tab. USB, device-list, and wireless mirror sessions use the selected mode after their mirror opens. A USB recovery uses the current startup setting. Camera and background-only capture do not start sndcpy.
- A mirror that starts its own audio also stops it when the mirror disconnects. The shared sndcpy player handles one device at a time. In mute mode the app waits for PCM, saves the selected device's Android media volume and lowers it to zero. At stop it restores the saved setting if the media volume is still zero. If ADB is unavailable, the app retries restoration when it sees the device again during the same app run.
- The bundled sndcpy stream uses fixed 48 kHz stereo PCM and remains the compatibility choice for existing settings. Audio playback is independent of video recording.

### Native audio quality and playback buffer

- Add **Audio quality** under Start Config with AAC targets of 64, 96, and 160 kbps, uncompressed native PCM, and a **Compatibility (sndcpy)** setting. Add a separate saved **Playback buffer** setting with 80, 110, and 150 ms requests on the computer. The existing defaults use the compatibility stream and the stable 150 ms buffer.
- QtScrcpyCore opens the audio socket in the verified scrcpy 4.1 handshake for both Reverse and Forward. It sends stereo 48 kHz PCM to the app's existing Qt audio output. AAC decoding uses FFmpeg when its build includes the decoder and Windows Media Foundation when needed. If no AAC decoder is available, the app negotiates native PCM. The server captures the Android output for the laptop-only mode on Android 11 and newer. Keeping playback on both devices uses playback duplication on Android 13 and newer.
- The app switches to sndcpy if the server declines native audio while the mirror remains connected or the audio stream never produces PCM. If the complete native-enabled session fails during startup, the app tries once with the same display settings and a fresh tunnel in compatibility mode. A fatal server failure after the mirror opens follows the existing disconnect behavior.
- A smaller buffer can reduce local playback delay, while a lower AAC bitrate limits audio traffic. The phone encoder, connection, and playback device all affect end-to-end latency. The manual Audio tab remains available. Audio controls are translated in all five catalogs.

The earlier editor-only prototypes are documented in docs/DeferredKeymapControls.md.

## Validation and submission status

Windows x64 Release built successfully with the configured Visual Studio 2022 and Qt 5.15.2 toolchain. The app editor and Core CTest suites each passed (1/1). `lrelease` generated all five QM files with 319 finished translations and no unfinished strings. On a connected Redmi Note 9S (864 x 1920), the first double-click opened one mirror window; a repeated double-click showed the already-connected status without a connection failure or a second window. Pressing USB Connect with that same mirror open reused the session and left the window running. Touch behavior, mouse-look edges, fullscreen transitions, and wireless pairing/discovery still need separate device checks.

The follow-up Windows x64 Release build and startup smoke test passed. The editor test covers option ordering, new-map defaults, Fire serialization, and saving the reference viewport and rectangle. The Core suite passed four consecutive runs, including checks for scaled circles, pixel rounding, the look rectangle, and randomized walk and sprint bounds. All five translation catalogs were rebuilt. The USB unplug and PUBG checks remain pending. The bundled ADB could not start its local daemon during this validation.

See docs/UpstreamChanges.md for the file inventory and docs/DeferredKeymapControls.md for the rolled-back prototypes. These changes have not been uploaded. Keep the app and Core reviews separate; do not submit the app as though it includes the Core source.
