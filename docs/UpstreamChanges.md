# Change inventory for upstream review

This document describes the current local working-tree changes in QtScrcpy and its QtScrcpyCore submodule. It is a review guide; it does not mean any change has been committed, uploaded, or accepted upstream.

## Repository map and release baseline

- The desktop application is a fork of [barry-ran/QtScrcpy](https://github.com/barry-ran/QtScrcpy). The local desktop baseline is `420558e` (live mapping editor and display controls).
- `QtScrcpy/QtScrcpyCore` is a separate Git submodule and a fork of [barry-ran/QtScrcpyCore](https://github.com/barry-ran/QtScrcpyCore). Review its source and tests in that repository, then update the desktop submodule pointer.
- The desktop uses Qt, ADB and the bundled scrcpy server. Core handles the device session, protocol and touch/key mapping. `android-keymap-editor/` is the local Gradle Android companion. It edits the same JSON profiles and exchanges catalog, edits and input state through an authenticated ADB reverse connection.
- Start with [the keymap guide](LiveKeyMappings.md), [the Android companion guide](../android-keymap-editor/README.md) and [the next PR draft](../UPSTREAM_MESSAGE.md). The latest local package documented here is `output/x64/MobileKeymapEditor27`, with Android companion 0.27.

## Follow-up changes through companion 0.27

| Area | Current behavior and implementation |
| --- | --- |
| Session modes | Start Config selects control with display or without display. On Windows, the headless mode uses the selected USB or Wi-Fi ADB transport and runs the server with video and audio disabled. Start, USB, Wi-Fi and the phone list use the same selection. See `dialog.cpp`, `controlonlywindow.cpp` and Core's server/device code. |
| Recovery | The optional startup setting restores the previous session type within 30 seconds for the same ADB identity after transport loss or replacement. Manual stop/close cancels recovery. Recovery does not replay one-time app launch. See `dialogdeviceoptions.cpp` and `deviceoptionstate.h`. |
| Display geometry | Headless mode polls logical display bounds and rotation every 500 ms with a quiet ADB process. The filter drains the dump, avoiding the early-close Broken pipe. Temporary failures retain the last valid geometry. |
| Capture and pointer | Capture waits for the companion handshake. Failed setup leaves the desktop cursor available and preserves the selected pointer mode. Ctrl changes play/pointer mode and Esc releases capture. The game pointer now uses the same normalized coordinates in the editor and outside it. Android browsing uses native UHID. |
| Input and typing | Eligible joystick profiles retain the active steering touch when switching to the game pointer, including with Shift held. Typing is initially off on the phone and the toggle is available with either pointer and without a map. Arabic and other non-ASCII text use UTF-8 clipboard paste in mirrored and headless sessions, which changes the phone clipboard. The desktop toolbar cannot take gameplay focus and routes Space back to the video if it receives it. |
| Editors | The phone selects or clears the active headless keymap, saved separately from the mirrored map. The editor handles unsaved changes and checks revisions on save. It supports physical bindings, mouse bindings, resizing, and localized controls. The launcher and typing toggle drag as one ordered group. The desktop landscape overlay is anchored to the image edge. A narrow portrait mirror can dock the editor directly beside the image. |
| Fullscreen | Windows mirrors that enter fullscreen from a maximized window change the native frame while retaining maximization, then restore the original frame on Esc. |
| Wheel regions | Optional scroll and pinch regions are separate map elements. Opposite types cannot overlap. Both editors use the same normalized bounds and binding schema, with gestures starting at the pointer. |
| Sensor privacy | Status checks use read-only Android diagnostics. The companion APK also provides a temporary ADB-shell entry point that tries named global privacy methods and reads back the result. The verified Redmi Note 9S Android 12 transaction remains a fallback. Other devices depend on the ROM, available methods and ADB permissions. |

Build and input-test results for 0.27 were verified locally. Physical-device cursor continuity, visual editor placement, Windows fullscreen transition, Wi-Fi recovery and sensor compatibility across ROMs still require direct verification. Earlier build and diagnostic notes below are historical where they differ from this inventory.

## QtScrcpyCore

The Core changes are in a separate Git repository under QtScrcpy/QtScrcpyCore and should be reviewed and proposed separately.

- include/keymapjoystickgeometry.h centralizes the joystick ring, sprint-handle and touch-distance calculations used by the editor and input converter.
- src/device/controller/inputconvert/inputconvertgame.* adds optional hold-to-sprint, shared directional touch state, handling for simultaneous/opposing keys and diagonals, explicit game-map activation, and cleanup of held touches/keys when mappings change or stop.
- src/device/controller/inputconvert/keymap/keymap.* validates and interprets the additional optional fields while preserving existing mapping behavior.
- include/keymapphysicalkey.h and the normal/game converters add an optional physical-position resolver for key mappings. The setting is opt-in; ordinary input still uses the original event path.
- src/device/controller/controller.* and src/device/device.* expose the input-mode/cursor operations needed by the app and avoid transferring desktop cursor ownership to inactive group windows.
- src/device/server/server.* and related headers improve readiness tracking and diagnostic messages for video/control channel startup, including incomplete-session cleanup and Reverse-to-Forward fallback reporting.
- src/device/server/server.* opens the audio socket between video and control for supported scrcpy 4.1 sessions and distinguishes a Forward startup failure from the shutdown of an established session. src/device/nativeaudiostream.* parses audio headers and feeds decoded 48 kHz stereo PCM through the device signal. src/device/windowsaacdecoder.* uses Media Foundation when the bundled FFmpeg build lacks AAC.
- Touch serialization retains pressure on contact DOWN and MOVE and clears it on UP.
- tests/ contains the Core regression suite for mapping order, cleanup, joystick/sprint geometry, touch lifecycle, and edge handling.

## QtScrcpy application

The phone window keeps its native maximized state when the stream rotates, and saves the maximized flag separately from the restored geometry per device. The mirror forwards Tab to phone input while the keymap editor retains keyboard traversal. Host volume media keys are left to the desktop, and plain function keys remain available to keymaps.

Normal phone windows preserve the video aspect ratio during Windows border and corner drags and when restoring saved geometry. Toolbars and skin margins are included in the window dimensions. Monitor brightness keys stay with the desktop.

Windows native border drags own the window geometry while sizing, and OpenGL fullscreen uses the native border recommended by Qt for system overlay composition. Startup settings are saved before connection and on window close, including the manual video values while a preset is selected. Pressing F in mapped mouse-look mode releases the current look touch and the next mouse movement starts a fresh one.

Mouse gestures that start in the empty margins of a maximized or fullscreen phone window are consumed through release so they neither move the window nor inject an unmatched touch into the phone.

Restoring the phone window, including by dragging its Windows title bar, recalculates the normal window size for the current video orientation.

On Windows, Control without display opens a compact input window for the selected USB or wireless ADB device. The server runs with video and audio disabled. UHID handles pointer movement and clicks, and the existing game converter injects mapped touchscreen events using the primary display's logical dimensions. Ctrl switches modes, Esc releases input, and a detected screen rotation leaves the game map and returns to the phone pointer. Map selection and editing for this mode are available in the phone overlay.

### Live key-map editor

- The optional Android companion opens from Control without display. Its editor exchanges keymaps and revisions with the desktop over an authenticated ADB reverse connection and uses Android's user-granted overlay API.

- The desktop editor floats above the landscape image and can dock beside a narrow portrait image. Its compact launcher can be dragged or flicked between edges, and the editor header can move both controls to the opposite side.
- The floating editor matches the visible phone image height and slides and fades in and out. Start and Stop share the Windows action row. Session mode is selected in Start Config.

- The physical-position and labels-only options remain above the editor's scroll area. Maps can opt into landscape-only or portrait-only activation. The default and older maps allow both orientations, and the control-only window reads this choice from the selected map.

- QtScrcpy/ui/videoformkeymap.cpp, videoform.* and the related UI source integrate map selection and editing with the phone display.
- ui/keymapeditor.*, ui/keymapeditorproperties.cpp and ui/keymapvisual.* provide the palette, drag preview, overlay markers, property editing, binding capture, deletion, opacity, labels-only display, and map validation.
- util/keymapfiles.* handles bundled/user map lookup and named-map persistence. Packaged defaults stay separate from writable user data. util/config.* stores the last selection, no-map state, editor preferences, phone-window opacity, and general application settings.
- docs/LiveKeyMappings.md describes use and compatibility.
- groupcontroller/* suspends forwarded gameplay input for followers while their editor is open and releases held input when the host loses focus or disconnects.

### Main and phone-window UI

- ui/dialog.* and ui/dialog.ui reorganize connection, audio, diagnostics, settings, and display options into task-focused views. Existing wired and legacy wireless connections remain present; pairing and mDNS service discovery are asynchronous.
- ui/dialog.* now treats a selected device with an existing Core session as an idempotent request: it raises/restores the associated VideoForm and reports that the phone is already connected, instead of attempting a duplicate connectDevice call and misreporting Core's expected refusal as a connection failure. The USB flow checks the selected USB target before its stop-all/restart sequence, reusing the current mirror for the same phone while preserving the existing fresh-start path for another target.
- ui/videoform.* improves staged USB startup diagnostics and hosts the existing phone toolbar beside the display. The toolbar's artificial expanding spacer was removed so its buttons remain adjacent at every window height.
- ui/toolform.* retains the toolbar actions and adds the per-device opacity popover.
- ui/encoderpreset.cpp adds named encoder presets and a MediaTek-only warning for the related controls.
- main.cpp, util/appstyle.* and res/qss/{modern,dark}.qss apply and persist Light/Dark appearance. The default remains the existing light theme; the selected theme applies immediately and is saved in config.ini.
- uibase/keepratiowidget.* and the associated video-window code keep preview geometry synchronized while the editor panel is open.
- fontawesome/iconhelper.* provides glyph rendering used by the editor launcher.
- res/i18n/* contains the five catalogs (English, Chinese, Japanese, Korean, Arabic) and compiled QM resources. Translation sources should be checked alongside UI text changes.
- tests/keymap_editor/ contains the app-side editor/storage regression executable.

### Audio startup and playback

- ui/dialog.* and ui/dialog.ui apply the saved Start Config audio mode to a new display mirror and stop its automatic audio when that mirror disconnects. Existing manual controls remain in the Audio tab.
- util/config.* persists the mode with the other startup settings, defaulting to off if the new key is missing or invalid.
- The startup UI and profile settings expose native AAC quality presets and independent playback-buffer sizes. The compatibility preset keeps the bundled sndcpy capture workflow. Decoder and playback errors release the audio channel, with sndcpy fallback for declined capture while mirroring is active.
- Presets requesting AAC negotiate native PCM when the computer lacks an AAC decoder. This covers the bundled macOS FFmpeg configuration, which currently enables only the H.264 decoder. The Android capture routes and their version requirements apply to both codecs.
- audio/audiooutput.* runs sndcpy asynchronously, plays the PCM stream through Qt Multimedia, and manages temporary Android media-volume changes for the mute mode. It requests a 150 ms playback buffer, drains the sink before trimming excess pending samples, and batches Windows Qt 5 writes into full periods. sndcpy/sndcpy.{bat,sh} start or install the bundled helper for the selected device.

### Earlier requested controls that are now deferred

The Fire palette marker and resizable mouse-look rectangle were removed. They are not part of the current implementation. The old marker metadata is editor-only and does not change the Core input converter; details are in docs/DeferredKeymapControls.md.

## Exact changed-file index

### Application repository

- Build and resources: QtScrcpy/CMakeLists.txt, QtScrcpy/main.cpp, QtScrcpy/res/res.qrc, QtScrcpy/res/i18n/CMakeLists.txt, QtScrcpy/res/i18n/{ar,en_US,ja_JP,ko_KR,zh_CN}.{ts,qm}, QtScrcpy/res/qss/{modern,dark}.qss.
- Shared utilities and mapping storage: QtScrcpy/util/{appstyle,config,keymapfiles}.{h,cpp}.
- Connection and main UI: QtScrcpy/ui/dialog.{cpp,h,ui}, QtScrcpy/ui/encoderpreset.cpp, QtScrcpy/ui/toolform.{cpp,h,ui}, QtScrcpy/ui/videoform.{cpp,h,ui}, and QtScrcpy/ui/videoformkeymap.cpp.
- Audio: QtScrcpy/audio/audiooutput.{cpp,h}, QtScrcpy/sndcpy/sndcpy.{bat,sh}.
- Editor and visuals: QtScrcpy/ui/keymapeditor.{cpp,h}, keymapeditorproperties.cpp, keymapvisual.{cpp,h}.
- Toolbar glyphs and grouped input: QtScrcpy/fontawesome/iconhelper.{cpp,h}, QtScrcpy/groupcontroller/groupcontroller.{cpp,h}.
- Preview layout: QtScrcpy/uibase/keepratiowidget.{cpp,h}.
- Submodule pointer: QtScrcpy/QtScrcpyCore (the Core repository changes are listed below).
- Verification and documentation: tests/keymap_editor/{CMakeLists.txt,keymap_editor_test.cpp}, docs/{LiveKeyMappings,DeferredKeymapControls,UpstreamChanges}.md, and UPSTREAM_MESSAGE.md.

### Core submodule

- Public surface and geometry: include/QtScrcpyCore.h, include/keymapjoystickgeometry.h, include/keymapphysicalkey.h.
- Input lifecycle and mapping: src/device/controller/controller.{cpp,h}, src/device/controller/inputconvert/inputconvertbase.h, inputconvertgame.{cpp,h}, inputconvertnormal.cpp, inputconvert/keymap/keymap.{cpp,h}.
- Device and server startup: src/device/device.{cpp,h}, src/device/server/server.{cpp,h}, src/device/server/tcpserver.h.
- Regression coverage: tests/CMakeLists.txt and tests/keymap_input_test.cpp.

## Compatibility properties to preserve

- Existing map files continue to load; unrecognized JSON fields are preserved when the editor saves a map.
- Users can explicitly select **No mapping** and retain ordinary phone mouse/keyboard operation.
- Sprint, physical key positions, labels-only display, and opacity controls remain optional.
- Existing toolbar actions, connection modes, and advanced display settings remain available.
- The editor suspends mapped gameplay input while active and must release held input on all exit/focus-loss paths.

## Local verification record

- Qt Linguist lupdate refreshed the five TS files. All 319 extracted messages have finished translations, and lrelease generated the English, Chinese, Japanese, Korean, and Arabic QM catalogs.
- Windows x64 Release built successfully with Visual Studio 2022, Windows SDK 10.0.26100, and Qt 5.15.2. The executable is at output/x64/Release/QtScrcpy.exe.
- The app editor suite built and passed: 1 of 1 CTest tests. The Core suite built and passed: 1 of 1 CTest tests.
- A CRLF-aware git diff whitespace check passed, and the new documentation has no trailing spaces. Git reports the repository's existing CRLF line-ending conversions in a few files.
- Audio startup follow-up: Windows x64 Release built and opened with a temporary Arabic profile and a mock ADB. A focused test checked all three saved values, the default for an existing profile, the fallback for an invalid value, and the localized Qt controls. Loopback PCM tests passed for early socket retry, first-frame muting, restoration on stop, preservation of a manual volume change, retry after device loss, and switching between device serials. Both existing CTest suites passed. The automatic modes still need a real-device run.
- Audio playback follow-up: built and packaged Windows x64 Release. With an 840 ms simulated PCM stream and uneven TCP delivery, the 40 ms implementation submitted 680 ms to Qt. The revised implementation submitted all 840 ms. The startup retry and four mock ADB volume scenarios also passed. Handset playback and perceived delay need a separate check.
- Native audio follow-up: Windows x64 Release built and started from its packaged folder using an isolated Arabic profile and mock ADB. The Qt 5.15.2 Windows loopback tests checked both tunnel directions, codec arguments, the control channel, an early Forward failure, server-side audio disable, and raw PCM. A Media Foundation-generated stereo AAC fixture decoded through the application packet reader, and tests covered the first-PCM timeout, fragmented input, and invalid codec headers. Both Core CTest cases and the app key-map test passed. Local Qt output checks covered all three buffer settings. A handset was unavailable for an end-to-end latency measurement.
- Real-device check on a Redmi Note 9S (864 x 1920): the first device-list double-click opened the mirror; double-clicking the same phone again showed “The phone is already connected.”, produced no connection-failure state, and retained exactly one phone window. Pressing USB Connect with that phone open kept the same mirror/session instead of closing and restarting it. Touch behavior, mouse-look edges, fullscreen transitions, and wireless pairing/discovery still need separate device checks.

## Submission structure

The app and Core use separate Git repositories. Do not submit the app change as if it contains the Core source: first prepare/review the Core diff, then point the app change at that Core revision. Keep the eventual app pull request focused, include this inventory, and do not upload until the user explicitly asks.
# Mouse-look timing diagnostics

The trial that used a narrower restart area and added a predictive vertical movement at frame edges was reverted. Normal mouse look carries only the observed mouse movement across touch restarts.

Set `QT_LOGGING_RULES=qtscrcpy.mouselook.trace.info=true` for a diagnostic run. The category logs game mouse-look touch actions (0 for down, 1 for up, 2 for move), their frame coordinates, the host timestamp when each message was posted, its wait before socket write, the write call duration, and whether the local socket accepted the packet. The timings are from the host monotonic clock. Socket acceptance provides no timestamp for Android delivery or game processing. Logging is disabled by default.
