package org.qtscrcpy.keymapeditor;

import android.content.Context;
import android.text.InputType;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;
import java.util.function.Consumer;
import org.json.JSONObject;

final class PropertyEditor extends LinearLayout {
    private final Runnable changed;
    private Consumer<String> binding;
    private Button capture;
    private Button primaryBinding;
    private final Consumer<Boolean> bindingChanged;

    PropertyEditor(Context context, Runnable changed, Consumer<Boolean> bindingChanged) {
        super(context);
        this.changed = changed;
        this.bindingChanged = bindingChanged;
        setOrientation(VERTICAL);
        EditorStyle.space(this, 5);
    }

    void showProperties(JSONObject map, Keymap.Marker marker, MarkerCanvas canvas, Runnable refresh, Runnable delete) {
        cancelBinding();
        primaryBinding = null;
        removeAllViews();
        if (marker == null) {
            keyField("switchKey", map);
            return;
        }
        JSONObject node = marker.control;
        JSONObject visual = marker.visual;
        int kind = marker.kind;
        if (Keymap.wheelZone(node)) {
            TextView label = new TextView(getContext());
            SeekBar strength = new SeekBar(getContext());
            strength.setMax(75);
            strength.setProgress((int) Keymap.bound(node.optInt("strength", 25), 5, 80) - 5);
            label.setText(getContext().getString(R.string.wheel_distance, strength.getProgress() + 5));
            strength.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                @Override public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                    label.setText(getContext().getString(R.string.wheel_distance, progress + 5));
                    if (fromUser) {
                        Keymap.put(node, "strength", progress + 5);
                        changed.run();
                    }
                }
                @Override public void onStartTrackingTouch(SeekBar bar) {}
                @Override public void onStopTrackingTouch(SeekBar bar) {}
            });
            addView(label);
            addView(strength);
            action(getContext().getString(R.string.delete_control), delete);
            return;
        }
        if (kind == 6 || kind == 8) {
            mouseLook(marker, canvas, refresh);
            action(getContext().getString(R.string.delete_control), delete);
            return;
        }
        if (kind != 5) primaryBinding = keyField("key", node);
        JSONObject style = Keymap.child(visual, "editorVisual");
        number("scale", style, 1, .5, 2);
        opacity(visual);
        if (kind <= 3) toggle("randomTouch", visual);
        switch (kind) {
            case 0:
            case 1:
                toggle("switchMap", node);
                if (kind == 1) toggle("fireMotion", node);
                break;
            case 3:
                number("delay", findStep(node, marker), 100, 0, 60000);
                action("+", () -> {
                    JSONObject step = new JSONObject();
                    Keymap.put(step, "delay", 100);
                    Keymap.move(Keymap.child(step, "pos"), marker.point.optDouble("x") + .08,
                            marker.point.optDouble("y"));
                    node.optJSONArray("clickNodes").put(step);
                    refresh.run();
                });
                break;
            case 4:
                number("dragSpeed", node, 1, 0, 1);
                number("startDelay", node, 0, 0, 60000);
                break;
            case 5:
                joystick(marker, canvas, style, refresh);
                break;
            case 7:
                number("androidKey", node, 4, 0, 1000);
                break;
            default:
                break;
        }
        action(getContext().getString(R.string.delete_control), delete);
    }

    private void mouseLook(Keymap.Marker marker, MarkerCanvas canvas, Runnable refresh) {
        JSONObject node = marker.control;
        JSONObject area = node.optJSONObject("touchArea");
        check(R.string.random_look_area, area != null, enabled -> {
            if (enabled) Keymap.moveArea(Keymap.child(node, "touchArea"),
                    Math.max(.16, canvas.minLookWidth()), Math.max(.16, canvas.minLookHeight()));
            else node.remove("touchArea");
            refresh.run();
        });
        if (area != null) {
            number("width", area, .16, canvas.minLookWidth(), 1);
            number("height", area, .16, canvas.minLookHeight(), 1);
        }
        number("speedRatioX", node, node.optDouble("speedRatio", 1), .001, 60000);
        number("speedRatioY", node, node.optDouble("speedRatio", 2.25) / 2.25, .001, 60000);
        JSONObject eye = node.optJSONObject("smallEyes");
        check(R.string.enable_free_look, eye != null, enabled -> {
            if (enabled) {
                JSONObject added = Keymap.child(node, "smallEyes");
                Keymap.put(added, "type", "KMT_CLICK");
                Keymap.put(added, "key", "Key_Alt");
                Keymap.put(added, "switchMap", false);
                Keymap.put(added, "randomTouch", true);
                JSONObject start = node.optJSONObject("startPos");
                double x = start.optDouble("x", .5);
                Keymap.move(Keymap.child(added, "pos"), x + (x > .84 ? -.16 : .16), start.optDouble("y", .5));
            } else node.remove("smallEyes");
            refresh.run();
        });
        if (eye != null) {
            check(R.string.random_free_look, eye.optBoolean("randomTouch"), enabled -> {
                Keymap.put(eye, "randomTouch", enabled);
                changed.run();
            });
            primaryBinding = keyField("key", eye, getContext().getString(R.string.free_look_key), "—");
            number(getContext().getString(R.string.free_look_scale),
                    Keymap.child(eye, "editorVisual").optDouble("scale", 1) * 100, 50, 200,
                    value -> Keymap.put(Keymap.child(eye, "editorVisual"), "scale", value / 100));
            opacity(eye);
        }
    }

    private void joystick(Keymap.Marker marker, MarkerCanvas canvas, JSONObject style, Runnable refresh) {
        JSONObject node = marker.control;
        JSONObject sprint = node.optJSONObject("sprint");
        check(R.string.joystick_with_pointer, node.optBoolean("activeWithPointer"), on -> {
            Keymap.put(node, "activeWithPointer", on);
            changed.run();
        });
        boolean enabled = sprint != null && sprint.optBoolean("enabled");
        boolean random = node.optBoolean("randomTouch");
        boolean followRing = style.optBoolean("followRing");
        check(R.string.vary_joystick, random, on -> {
            Keymap.put(node, "randomTouch", on);
            refresh.run();
        });
        if (!enabled && !random) {
            check(R.string.walk_to_edge, followRing, on -> {
                Keymap.put(style, "followRing", on);
                refresh.run();
            });
        }
        for (int i = 0; i < Keymap.DIRECTION_KEYS.length; i++) {
            keyField(Keymap.DIRECTION_KEYS[i], node);
            if (!enabled && !random && !followRing) number(Keymap.DIRECTION_OFFSETS[i], node, .1, 0, 1);
        }
        check(R.string.hold_to_sprint, enabled, on -> {
            JSONObject next = Keymap.child(node, "sprint");
            Keymap.put(next, "enabled", on);
            if (on && !next.has("key")) Keymap.put(next, "key", "Key_Shift");
            if (on && !next.has("gap") && !next.has("multiplier") && !next.has("radiusFraction")) {
                Keymap.put(next, "gap", .5);
            }
            refresh.run();
        });
        if (enabled) {
            keyField("key", sprint, getContext().getString(R.string.sprint_binding), "Key_Shift");
            double ring = canvas.sprintRingPixels(marker);
            if (ring > 0) {
                number(getContext().getString(R.string.sprint_gap),
                        canvas.sprintGap(marker, sprint) * ring, 0, canvas.maxSprintGap(marker) * ring,
                        value -> Keymap.put(sprint, "gap", value / ring));
            }
        }
    }

    private JSONObject findStep(JSONObject node, Keymap.Marker marker) {
        var steps = node.optJSONArray("clickNodes");
        for (int i = 0; steps != null && i < steps.length(); i++) {
            JSONObject step = steps.optJSONObject(i);
            if (step != null && step.optJSONObject("pos") == marker.point) return step;
        }
        return new JSONObject();
    }

    private void opacity(JSONObject visual) {
        TextView label = new TextView(getContext());
        SeekBar slider = new SeekBar(getContext());
        slider.setMax(90);
        slider.setProgress((int) Math.round(100 * Keymap.bound(visual.optDouble("opacity", 1), .1, 1)) - 10);
        slider.setContentDescription(getContext().getString(R.string.opacity_percent, slider.getProgress() + 10));
        label.setText(getContext().getString(R.string.opacity_percent, slider.getProgress() + 10));
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                label.setText(getContext().getString(R.string.opacity_percent, progress + 10));
                if (fromUser) {
                    Keymap.put(visual, "opacity", (progress + 10) / 100.0);
                    changed.run();
                }
            }
            @Override public void onStartTrackingTouch(SeekBar bar) {}
            @Override public void onStopTrackingTouch(SeekBar bar) {}
        });
        addView(label);
        addView(slider);
    }

    private void action(String label, Runnable run) {
        Button button = new Button(getContext());
        EditorStyle.button(button, false);
        button.setText(label);
        button.setOnClickListener(v -> run.run());
        addView(button);
    }

    private void toggle(String name, JSONObject node) {
        check(propertyLabel(name), node.optBoolean(name), enabled -> {
            Keymap.put(node, name, enabled);
            changed.run();
        });
    }

    private void check(int title, boolean checked, Consumer<Boolean> update) {
        check(getContext().getString(title), checked, update);
    }

    private void check(String title, boolean checked, Consumer<Boolean> update) {
        CheckBox field = new CheckBox(getContext());
        field.setText(title);
        field.setChecked(checked);
        field.setOnCheckedChangeListener((button, enabled) -> update.accept(enabled));
        addView(field);
    }

    private void number(String name, JSONObject node, double fallback, double min, double max) {
        number(propertyLabel(name), node.optDouble(name, fallback), min, max, value -> Keymap.put(node, name, value));
    }

    private void number(String name, double prior, double min, double max, Consumer<Double> update) {
        TextView label = new TextView(getContext());
        label.setText(name);
        addView(label);
        EditText field = new EditText(getContext());
        field.setSingleLine(true);
        field.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL);
        field.setText(prior == (long) prior ? Long.toString((long) prior) : Double.toString(prior));
        field.setOnFocusChangeListener((view, focused) -> {
            if (focused) return;
            try {
                double value = Double.parseDouble(field.getText().toString());
                if (Double.isFinite(value) && value >= min && value <= max && value != prior) {
                    update.accept(value);
                    changed.run();
                }
            } catch (NumberFormatException ignored) { }
        });
        addView(field);
    }

    private Button keyField(String key, JSONObject node) {
        return keyField(key, node, propertyLabel(key), "—");
    }

    private String propertyLabel(String field) {
        Context context = getContext();
        int resource = context.getResources().getIdentifier(
                "property_" + field.toLowerCase(java.util.Locale.ROOT), "string", context.getPackageName());
        return resource == 0 ? field : context.getString(resource);
    }

    private Button keyField(String key, JSONObject node, String label, String fallback) {
        Button button = new Button(getContext());
        EditorStyle.button(button, false);
        button.setText(label + " · " + node.optString(key, fallback));
        button.setOnClickListener(view -> {
            if (capture != null && capture != button) {
                capture.setText(getContext().getString(R.string.captured_binding));
            }
            capture = button;
            button.setText(R.string.binding);
            bindingChanged.accept(true);
            binding = value -> {
                Keymap.put(node, key, value);
                button.setText(label + " · " + value);
                changed.run();
            };
        });
        addView(button);
        return button;
    }

    void beginPrimaryBinding() {
        if (primaryBinding != null) {
            primaryBinding.performClick();
            Toast.makeText(getContext(), R.string.binding, Toast.LENGTH_SHORT).show();
        }
    }

    void cancelBinding() {
        if (binding != null) bindingChanged.accept(false);
        binding = null;
        capture = null;
    }

    void bindKey(String key) {
        if (binding != null && key.startsWith("Key_")) finishBinding(key);
    }

    boolean captureKey(KeyEvent event) {
        if (binding == null) return false;
        if (event.getAction() != KeyEvent.ACTION_DOWN || event.getRepeatCount() != 0) return true;
        String key = qtKey(event.getKeyCode());
        if (key != null) finishBinding(key);
        return true;
    }

    boolean captureMouse(MotionEvent event) {
        if (binding == null || !event.isFromSource(android.view.InputDevice.SOURCE_MOUSE)) return false;
        if (event.getActionMasked() == MotionEvent.ACTION_BUTTON_PRESS || event.getActionMasked() == MotionEvent.ACTION_DOWN) {
            int button = event.getActionButton() == 0 ? event.getButtonState() : event.getActionButton();
            if ((button & MotionEvent.BUTTON_PRIMARY) != 0) finishBinding("LeftButton");
            else if ((button & MotionEvent.BUTTON_SECONDARY) != 0) finishBinding("RightButton");
            else if ((button & MotionEvent.BUTTON_TERTIARY) != 0) finishBinding("MiddleButton");
        }
        return true;
    }

    private void finishBinding(String key) {
        var handler = binding;
        cancelBinding();
        handler.accept(key);
    }

    private static String qtKey(int code) {
        if (code >= KeyEvent.KEYCODE_A && code <= KeyEvent.KEYCODE_Z) {
            return "Key_" + (char) ('A' + code - KeyEvent.KEYCODE_A);
        }
        if (code >= KeyEvent.KEYCODE_0 && code <= KeyEvent.KEYCODE_9) {
            return "Key_" + (char) ('0' + code - KeyEvent.KEYCODE_0);
        }
        if (code >= KeyEvent.KEYCODE_F1 && code <= KeyEvent.KEYCODE_F12) {
            return "Key_F" + (code - KeyEvent.KEYCODE_F1 + 1);
        }
        switch (code) {
            case KeyEvent.KEYCODE_SPACE: return "Key_Space";
            case KeyEvent.KEYCODE_TAB: return "Key_Tab";
            case KeyEvent.KEYCODE_ENTER: return "Key_Return";
            case KeyEvent.KEYCODE_ESCAPE: return "Key_Escape";
            case KeyEvent.KEYCODE_CTRL_LEFT:
            case KeyEvent.KEYCODE_CTRL_RIGHT: return "Key_Control";
            case KeyEvent.KEYCODE_SHIFT_LEFT:
            case KeyEvent.KEYCODE_SHIFT_RIGHT: return "Key_Shift";
            case KeyEvent.KEYCODE_ALT_LEFT:
            case KeyEvent.KEYCODE_ALT_RIGHT: return "Key_Alt";
            case KeyEvent.KEYCODE_DPAD_UP: return "Key_Up";
            case KeyEvent.KEYCODE_DPAD_DOWN: return "Key_Down";
            case KeyEvent.KEYCODE_DPAD_LEFT: return "Key_Left";
            case KeyEvent.KEYCODE_DPAD_RIGHT: return "Key_Right";
            case KeyEvent.KEYCODE_MINUS: return "Key_Minus";
            case KeyEvent.KEYCODE_EQUALS: return "Key_Equal";
            case KeyEvent.KEYCODE_GRAVE: return "Key_QuoteLeft";
            case KeyEvent.KEYCODE_COMMA: return "Key_Comma";
            case KeyEvent.KEYCODE_PERIOD: return "Key_Period";
            case KeyEvent.KEYCODE_SLASH: return "Key_Slash";
            case KeyEvent.KEYCODE_DEL: return "Key_Backspace";
            case KeyEvent.KEYCODE_FORWARD_DEL: return "Key_Delete";
            default: return null;
        }
    }
}
