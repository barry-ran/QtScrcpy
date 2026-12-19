# Earlier editor-only control prototypes

The subsequent implementation is described in [LiveKeyMappings.md](LiveKeyMappings.md). This record describes the prototypes as they existed before that implementation.

The Fire marker and resizable mouse-look box were prototyped in the editor and then removed at the user's request. This note records what the code actually did, which files it touched, and the limits of that prototype.

## Fire marker prototype

The prototype was an editor presentation variant of the existing KMT_CLICK control:

- The palette offered a Fire entry, rendered with a distinct crosshair icon through KeyMapVisual::Kind.
- A placed marker was serialized as the existing KMT_CLICK JSON type with an editor-only editorVisual.fire flag.
- If LeftButton was unused, the editor initially assigned it; a second conflicting marker was left unbound.
- It used the ordinary mapped input lifecycle. It did not implement a separate firing movement model or a new Core touch action.

The prototype touched ui/keymapeditor.cpp, ui/keymapvisual.h, ui/keymapvisual.cpp, and its app-editor tests. Those branches and tests have been removed. If an ordinary fire-oriented marker is reconsidered, keep it a clear UI alias for a standard click/hold and preserve existing bindings.

## Resizable mouse-look rectangle prototype

The prototype stored normalized editor metadata at mouseMoveMap.editorVisual.lookArea:

- Its dimensions defaulted to 0.16 of the preview width and height.
- A dashed box was drawn around the mouse-look marker at mouseMoveMap.startPos.
- Dragging an edge changed the width or height symmetrically around that center; dragging inside moved the center.
- The Core input path did not read lookArea; the active look touch still began at startPos and subsequent movement was governed by mouse movement. This did not implement the requested behavior of using the rectangle to choose an initial contact point.

The drawing, hit testing, resizing, and associated editor tests were removed from ui/keymapeditor.cpp and tests/keymap_editor/keymap_editor_test.cpp. Normal dragging of the mouse-look marker remains. Existing JSON maps may still contain the old editorVisual.lookArea field; the editor treats unknown metadata as opaque and does not use it.

## Re-entry notes

For future UI work, the relevant abstractions are:

- KeyMapEditor::Marker and KeyMapEditor::markers() in ui/keymapeditor.* describe editable controls.
- KeyMapVisual::Kind, paint(), and pixmap() in ui/keymapvisual.* provide consistent graphics in the palette and on the preview.
- KeyMapEditor::addNode() creates JSON nodes; nodeLabel() and refreshNodes() supply the list representation.
- tests/keymap_editor/keymap_editor_test.cpp exercises JSON preservation, placement, dragging, and editor interactions.
