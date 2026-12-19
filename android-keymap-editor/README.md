# QtScrcpy Android keymap editor

Open this directory in Android Studio. The application uses Java and Android platform widgets. It targets Android 16 with a minimum of Android 8. The Windows control-only connection still depends on the phone supporting the scrcpy UHID mouse.

## Use with QtScrcpy

1. Keep `QtScrcpyKeymapEditor.apk` beside the QtScrcpy executable.
2. Connect the unlocked phone over USB or wireless ADB. In Start Config choose **Control without display**, then start the session.
3. Select **Capture mouse and keyboard** for control alone, or **Edit on phone** to capture input and open an editor session. QtScrcpy installs or updates the companion if needed and shows progress. With overlay permission already granted, **Buttons** appears directly over the current app. If Android asks for **Display over other apps**, grant it in Settings and return to the companion.
4. Open **Buttons** on the phone. Select a map. Drag a palette item from the panel, move a marker with touch or mouse, or pinch a selected marker to resize it. Use the property controls to bind inputs and adjust settings.
5. Select **Save** to write the map back to the laptop. **Done** ends the editing overlay. Disconnecting USB or stopping the companion ends its session.

The launcher is movable between screen edges. The editor also has a side-switch button. Control mapping is suspended while the Android editor is open, and desktop input stays available for navigation and key capture through the phone pointer.

The launcher and properties panel respect visible system bars. The panel uses at most half of the available display width and follows the system light or dark theme. Confirmation dialogs are modal within the editor, and opacity is adjusted by a slider.

The phone launcher is an icon. The launcher and panel can use the space released by hidden system bars, while controls avoid the camera cutout. The editor requests window focus for text entry. With **Show key labels during play** enabled, the selected map's labels appear in a separate non-touchable overlay while the editor is closed. Android may hide overlays on protected screens.

Double-tap a control with a single binding to assign a new keyboard or mouse input. Controls with multiple bindings use their individual property fields. Select a marker to reveal its delete button. When **Use physical key positions** is enabled, assignment uses the same Windows scan-code mapping as the desktop editor, including with an Arabic keyboard layout. The desktop sends the resulting key through the authenticated USB session.

Map and orientation selection use scrollable lists. Choosing another map with unsaved edits shows Save, Discard, and Cancel before switching. The controls on screen have a compact list that highlights the current selection. The properties scroll between the fixed editor header and the system navigation bar. The advanced JSON dialog scrolls its text independently of its title and actions.

Drag an edge or corner of the mouse-look touch area to resize it around the opposite edge. The Android mouse pointer shows horizontal, vertical, or diagonal resize directions. The properties panel is narrower in landscape, leaving more room for the touch canvas.

Mouse-look properties include the random start rectangle and the linked free-look marker, with its own binding, size, opacity, and random start. The rectangle uses the desktop editor's minimum-size rule in logical display units and is bounded by the display. Joystick properties follow the desktop visibility rules for random paths, edge walking, and direction distances. Enabling sprint shows a linked handle above the joystick; dragging it or editing the preview-pixel gap updates the same normalized gap used by the desktop.

The mouse-look rectangle and free-look link share the same dashed outline style. The sprint link stays outside the joystick marker, and a marker changes color while it is waiting for a binding.

The editing icon is hidden and does not accept input while the pointer is off, both in the mirrored desktop window and on the phone in control without display. The phone confirms the launcher state before mapped game input resumes. **Move and sprint while the pointer is visible** is optional per joystick and is off in older maps. It applies to both the desktop window and control without display.

## Synchronization and permissions

control without display offers a game pointer and an Android browsing pointer. Use the game pointer for simultaneous joystick movement and pointer motion. Use the Android browsing pointer to interact with system UI such as the notification shade. In the desktop mirrored window, maps that allow joystick movement with the pointer visible also show a typing toggle beside the buttons launcher.

The Android app's language selection also applies when the phone properties panel is opened. Automatic follows the system locale. The phone and desktop use the same Tabler keyboard and keyboard-off icon pair.

Choose **Control without display** in QtScrcpy's startup settings before connecting. It uses the selected ADB transport, USB or Wi-Fi, and starts a control channel without a video or audio stream. In game-pointer mode the two views share one loaded map and touch allocator, so switching views keeps the steering touch when the map allows movement with the pointer visible.

Choose or clear the active keymap in the phone editor. **No keymap** leaves pointer control available and removes game bindings. This selection is saved separately from the desktop mirror's keymap.

The phone's typing button is available with either pointer and starts disabled when input is captured. Non-ASCII text from the desktop uses Android's clipboard paste, which changes the phone clipboard.

The desktop waits for the phone overlay to become ready before capturing input. A setup failure leaves capture off and keeps the selected pointer mode. Drag either the editor or typing button to move the pair. The two buttons keep the same order on both sides.

The phone editor uses the game cursor appearance with Game pointer selected. With Android browsing selected, the editor uses the platform cursor. The editor and typing buttons stay together while the editor is open and sit clear of the system gesture area.

The desktop places the editor beside a portrait mirror when half the video width is too narrow. Landscape mirrors keep the editor over the video. On Windows, entering full screen from a maximized mirror preserves the maximized window state and updates the native frame.

Sensor privacy controls use the companion APK as a temporary ADB shell command. The command calls the phone's named global privacy methods and verifies the result. The phone's OS still decides whether the shell can make the change. The tested Redmi Note 9S Android 12 command is retained as a fallback.

In the mirrored window, a Ctrl tap can switch pointer modes while Shift is held. Maps that allow movement with the pointer visible keep the existing steering touch through that switch. Ending the session or disabling the map externally still releases held inputs.

Desktop keymaps use the existing QtScrcpy JSON schema and save path. The companion stores its last catalog in app-private preferences. Editing uses logical screen coordinates normalized to the overlay bounds. The laptop verifies the original file hash before replacing a map, so a concurrent laptop edit is not silently overwritten. The advanced JSON view exposes fields that lack a dedicated Android property control.

The desktop opens a loopback listener, establishes an ADB reverse mapping for the selected USB phone, then launches the companion with a one-session credential. The companion uses the network permission to connect to Android loopback. It does not require storage access, Accessibility, root, or screen-capture permission. The editing overlay uses Android's user-granted overlay permission and a foreground service. An app can choose to hide overlays.

## Offline build on the development laptop

Use Android SDK 36 and Gradle 8.14.3. Set `ANDROID_HOME` to `D:/Android/Sdk` and `GRADLE_USER_HOME` to `D:/.gradle`. Unset a conflicting `ANDROID_SDK_ROOT` in the build shell. Run `gradle --offline -Pandroid.aapt2FromMavenOverride=D:/Android/Sdk/build-tools/36.0.0/aapt2.exe :app:assembleDebug` to use the installed resource compiler. The build pins the cached Kotlin reflection patch level for the Gradle plugin classpath; the companion has no Kotlin runtime dependency.

For a desktop package, copy the signed APK from `app/build/outputs/apk/debug/app-debug.apk` next to QtScrcpy under the name `QtScrcpyKeymapEditor.apk`. Updates use Android's standard signing compatibility check.

With **Game pointer** selected, opening or closing the editor keeps the same software pointer and position. With **Android browsing pointer**, Android controls the native cursor.
