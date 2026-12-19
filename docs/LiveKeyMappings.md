# Edit key mappings over the phone display

For desktop mirroring, the landscape editor opens at the edge of the phone image. If half of a portrait image is too narrow, the editor opens in a column next to it. For control without display over USB or Wi-Fi, manage the active map in the [Android companion](../android-keymap-editor/README.md). Its independent selection includes **No keymap**. See [the fork inventory](UpstreamChanges.md) for implementation and review history.


Open a phone display and select the keyboard button beside the picture, or press
**Ctrl+Shift+K**. Use the shortcut in full-screen mode. Keyboard and mouse input
in the editor is kept on the computer.
Position controls over the live picture, edit their properties in the right
panel, then choose **Save** and **Done**.

Each control has a distinct shape in the palette, under the pointer during
dragging, and on the live picture. The outline shows where a control will land,
and a short animation confirms placement when system animations are enabled.
Select a marker and drag the **Marker size (%)** slider, type an exact value, or
scroll over the selected marker. All three use the same 50–200% range. The
delete button for the selected control sits outside the marker. Use **Remove**
in the properties panel when the canvas has no room beside the marker. Confirm the removal to apply it. Sizing
changes the display and grab area. For randomized taps, it also changes the touch radius around the same saved center. When sprint is enabled,
the joystick uses its displayed radius as the movement limit.
Use **Marker opacity (%)** to see more of the phone image through a marker during editing.
Mouse look and its optional free-look marker have separate opacity settings.

Choose a saved mapping from the list or choose **New** to create one and name it
when saving. The application stores mappings in the existing user key map
directory. Use **Open Keymap Directory** to add existing JSON files and
**Refresh** to update the list. The folder is also accessible from the main
settings before connecting a phone. **No mapping** restores ordinary phone controls.
The last saved selection, including **No mapping**, applies to newly opened
phone windows. The pointer starts visible. Use the mapping switch binding to
enter or leave gameplay. For a new map this is a standalone Ctrl tap; existing
maps retain their configured shortcut. A missing or unreadable last selection falls back to ordinary
controls.

Choose **Light** or **Dark** under **Advanced Config → Theme**. The preference is saved in config.ini and applies immediately.

If a mapping grabs the cursor, use **Ctrl+Shift+K** to open the editor or the
map's switch key to return to normal controls.

## Hold to sprint

Select the **Joystick** with the movement keys and enable **Hold to sprint**.
Use Shift or assign another keyboard key. Walking moves the virtual touch from
the joystick center to the ring. Holding Shift moves the same touch to the
distance shown by the center of the sprint handle. Release Shift to return to
the ring without releasing the directional key. On diagonals, the direction rotates with the movement keys.

Drag the sprint handle up, or adjust **Sprint gap (px)**. The field measures
the gap between the two marker outlines in the current preview. At zero, the
outlines touch. The saved gap is proportional to the joystick radius so the
control works at different display sizes. The available screen area limits
the adjustment.

New joysticks walk to the ring by default. Older maps keep their directional
offsets when sprint is off unless **Walk to joystick edge** is selected.
Sprint-enabled maps use the ring for walking. Old sprint settings are used to
place the handle until a new gap is saved.

## Touch regions

For a new tap, double tap, or timed tap sequence, **Random touch inside marker**
is checked. Align the entire circle with the game button. Any overlap with a
neighboring control is eligible for a tap. Resize the marker as needed. The
saved region scales with the phone image when the window is resized. A normal
tap holds its selected location until release.

**Fire** is a draggable tap region with its own icon and binding. The editor
assigns LeftButton if available. **Move touch while firing** adds small motion
inside the region for as long as the binding is held. Clear it to hold the
initial position, or use an ordinary tap mapping. Some game buttons treat
touch movement as aim or drag input.

Mouse look begins a contact inside the marked rectangle. Drag within the box
to move it or drag an edge to resize it. When this option is active, the icon stays at 40 logical pixels and each side of the rectangle stops at twice that size, limited by the available video. Actual looking follows the mouse
after contact begins. Free look has a separate circular start region and its own size control. New
joysticks enable **Vary joystick touch path**. The start varies near the center,
walking ends near the ring, and sprint uses the adjustable handle as a
minimum reach where the image bounds allow. The randomized direction can
deviate up to roughly six degrees from the requested direction.

Existing maps retain stored settings and keep historical behavior for omitted
options. Enable the new options when editing an existing map if desired.

## Verification checklist

The app's `tests/keymap_editor` and the Core submodule's `tests` are separate
CMake test projects. Configure them with the same Qt prefix and compiler used
for the app. Run CTest with the Qt runtime available.

- With a sprint-enabled map, try W, W+Shift, Shift before W, W+D+Shift,
  opposite direction keys, and different release orders. Check that Shift
  alone does not start a touch and releasing all direction keys stops movement.
- Hold a direction while opening the editor, switching windows, or leaving
  game mode. Verify the phone does not retain the movement input.
- Load an existing map, reposition controls in landscape and portrait,
  save and reopen it, and compare its untouched properties to the original.
- Switch between two named maps and **No mapping**, reopening the phone
  window after each selection. Verify that a missing last map leaves ordinary
  controls available.
- With a randomized map, compare the same tap and mouse-look regions with the
  editor open and after closing the panel. Verify repeated touch-downs stay
  within the circle or rectangle, including after a window resize.
- Start a USB mirror and unplug the phone while it is active. Verify that the
  mirror window closes and the main status returns to **Ready to connect**.
  Repeat with a second mirror open and verify the status names the remaining
  device.
- Check drag and keyboard capture in the editor with different window sizes,
  display scaling and black margins, and with each available renderer.
- With group control enabled, exercise the map switch key with an inactive
  follower. Open the editor during movement and check that followers release
  the held input and resume when the host closes the editor.

The edit workflow was informed by the
[ScrcpyKeyMapper](https://github.com/w4po/ScrcpyKeyMapper) project.

Select **Mapping switch key** to find **Show key labels during play**. On Windows
it appears below **Use physical key positions**, which matches keys by their
US-reference positions across input languages. Physical keys are enabled for
new Windows mappings. Key labels are enabled if no preference has been saved.
The physical-key setting is per profile and labels are an application preference.
