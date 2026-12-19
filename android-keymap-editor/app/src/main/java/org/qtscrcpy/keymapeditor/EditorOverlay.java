package org.qtscrcpy.keymapeditor;

import android.content.ClipData;
import android.content.Context;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.view.DragEvent;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowManager;
import android.view.WindowInsets;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class EditorOverlay implements AutoCloseable {
    interface Connection {
        void send(JSONObject packet);
    }

    private final Context context;
    private final WindowManager manager;
    private final Connection connection;
    private final Map<String, JSONObject> documents = new LinkedHashMap<>();
    private final List<String> names = new ArrayList<>();
    private final LinearLayout launcherGroup;
    private boolean editorGamePointer;
    private android.view.PointerIcon gamePointerIcon;
    private int gestureLeft;
    private int gestureRight;
    private final android.widget.ImageButton launcher;
    private final WindowManager.LayoutParams launcherParams;
    private FrameLayout root;
    private WindowManager.LayoutParams editorParams;
    private MarkerCanvas playLabels;
    private Button typingButton;
    private android.graphics.drawable.Drawable typingIcon;
    private boolean typingAvailable, typingEnabled;
    private LinearLayout panel;
    private MarkerCanvas canvas;
    private PropertyEditor properties;
    private LinearLayout mapped;
    private final Map<JSONObject, TextView> mappedRows = new java.util.IdentityHashMap<>();
    private Button save;
    private Button swap;
    private View mapPicker;
    private View orientationPicker;
    private JSONObject document = Keymap.fresh();
    private Keymap.Marker selected;
    private String name = "";
    private String revision = "";
    private boolean left;
    private boolean dirty;
    private boolean pendingSave;
    private boolean closeOnSaved;
    private String mapAfterSave;
    private boolean closing;
    private boolean pointerVisible = true;
    private boolean softwareCursor;
    private double softwareX, softwareY;
    private boolean closed;
    private boolean discardOnClose;
    private String pendingDocument;
    private boolean labelsOnly = true;
    private int pointerSpeed = 100;
    private FrameLayout dialogLayer;
    private final Rect systemBars = new Rect();
    private final Rect pendingBars = new Rect();
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable applyBars = () -> {
        if (systemBars.equals(pendingBars)) return;
        systemBars.set(pendingBars);
        layoutOverlay(false);
    };
    private android.animation.ValueAnimator launcherMotion;

    EditorOverlay(Context context, Connection connection) {
        this.context = context;
        this.connection = connection;
        manager = context.getSystemService(WindowManager.class);
        if (Build.VERSION.SDK_INT >= 30) {
            systemBars.set(visibleBars(manager.getCurrentWindowMetrics().getWindowInsets()));
            pendingBars.set(systemBars);
        }
        refreshGestureInsets();
        updatePlayLabels();
        launcherGroup = new LinearLayout(context);
        launcherGroup.setOrientation(LinearLayout.HORIZONTAL);
        launcherGroup.setLayoutDirection(View.LAYOUT_DIRECTION_LTR);
        launcher = new android.widget.ImageButton(context) {
            @Override protected void onDraw(android.graphics.Canvas canvas) {
                super.onDraw(canvas);
                if (playLabels != null) playLabels.drawPointerOnButton(canvas, this);
            }
        };
        launcher.setImageResource(R.drawable.ic_play_keys);
        launcher.setColorFilter(0xfff5fff6);
        launcher.setContentDescription(context.getString(R.string.buttons));
        EditorStyle.control(launcher, true);
        launcher.setPadding(dp(8), dp(8), dp(8), dp(8));
        watchInsets(launcherGroup);
        launcherGroup.addView(launcher, new LinearLayout.LayoutParams(dp(38), dp(38)));
        launcherParams = params(dp(38), dp(38), false, false);
        launcher.setOnClickListener(view -> {
            if (!pointerVisible) return;
            if (root == null) open();
            else requestClose();
        });
        launcher.setOnTouchListener(buttonDrag());
        launcherParams.x = rightLimit();
        launcherParams.y = launcherTop(launcherParams.x);
        manager.addView(launcherGroup, launcherParams);
    }

    private View.OnTouchListener buttonDrag() {
        return new View.OnTouchListener() {
            private float start;
            private int startX;
            private boolean dragged;

            @Override public boolean onTouch(View view, MotionEvent event) {
                switch (event.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        if (launcherMotion != null) launcherMotion.cancel();
                        start = event.getRawX();
                        startX = launcherParams.x;
                        dragged = false;
                        view.setPressed(true);
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        float distance = event.getRawX() - start;
                        if (dragged || Math.abs(distance) > ViewConfiguration.get(context).getScaledTouchSlop()) {
                            dragged = true;
                            view.setPressed(false);
                            launcherParams.x = (int) Keymap.bound(startX + distance, leftLimit(), rightLimit());
                            updateLauncherPosition();
                            positionTypingButton();
                            return true;
                        }
                        return true;
                    case MotionEvent.ACTION_CANCEL:
                    case MotionEvent.ACTION_UP:
                        view.setPressed(false);
                        if (dragged) {
                            left = launcherParams.x < (leftLimit() + rightLimit()) / 2;
                            layoutOverlay(true);
                        } else if (event.getActionMasked() == MotionEvent.ACTION_UP) {
                            view.performClick();
                        }
                        return true;
                    default:
                        return false;
                }
            }
        };
    }

    void setPointerVisible(boolean visible, int change) {
        pointerVisible = visible;
        launcher.setEnabled(visible);
        launcherGroup.setVisibility(visible && dialogLayer == null ? View.VISIBLE : View.INVISIBLE);
        if (visible) launcherParams.flags &= ~WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        else launcherParams.flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        if (launcherGroup.isAttachedToWindow()) updateLauncherPosition();
        updateTypingButton();
        JSONObject message = packet("pointer");
        Keymap.put(message, "visible", visible);
        Keymap.put(message, "change", change);
        connection.send(message);
    }

    private WindowManager.LayoutParams params(int width, int height, boolean focus, boolean editor) {
        int flags = WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS;
        if (!focus) flags |= WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE;
        if (editor) flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL;
        WindowManager.LayoutParams params = new WindowManager.LayoutParams(width, height,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY, flags, PixelFormat.TRANSLUCENT);
        params.gravity = Gravity.TOP | Gravity.LEFT;
        params.softInputMode = WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING;
        if (Build.VERSION.SDK_INT >= 30) {
            params.setFitInsetsTypes(0);
            params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        } else if (Build.VERSION.SDK_INT >= 28) {
            params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        }
        return params;
    }

    private int dp(float value) {
        return Math.round(value * context.getResources().getDisplayMetrics().density);
    }

    private Rect screen() {
        if (Build.VERSION.SDK_INT >= 30) return manager.getCurrentWindowMetrics().getBounds();
        android.graphics.Point size = new android.graphics.Point();
        manager.getDefaultDisplay().getRealSize(size);
        return new Rect(0, 0, size.x, size.y);
    }

    private void refreshGestureInsets() {
        if (Build.VERSION.SDK_INT < 30) return;
        var safe = manager.getCurrentWindowMetrics().getWindowInsets().getInsetsIgnoringVisibility(
                WindowInsets.Type.systemGestures() | WindowInsets.Type.displayCutout());
        gestureLeft = safe.left;
        gestureRight = safe.right;
    }

    private int leftLimit() { return Math.max(systemBars.left, gestureLeft) + dp(6); }

    private int rightLimit() {
        return Math.max(leftLimit(), screen().width() - Math.max(systemBars.right, gestureRight) - launcherParams.width - dp(6));
    }

    private Rect visibleBars(WindowInsets insets) {
        if (Build.VERSION.SDK_INT >= 30) {
            var bars = insets.getInsets(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
            return new Rect(bars.left, bars.top, bars.right, bars.bottom);
        }
        return new Rect(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                insets.getSystemWindowInsetRight(),
                Math.min(insets.getSystemWindowInsetBottom(), insets.getStableInsetBottom()));
    }

    private void watchInsets(View view) {
        view.setOnApplyWindowInsetsListener((target, insets) -> {
            if (root == null || target == root) {
                Rect next = visibleBars(Build.VERSION.SDK_INT >= 30
                        ? manager.getCurrentWindowMetrics().getWindowInsets() : insets);
                if (!pendingBars.equals(next)) {
                    // Repositioning an overlay can produce a transient inset report on some ROMs.
                    pendingBars.set(next);
                    handler.removeCallbacks(applyBars);
                    if (!systemBars.equals(next)) handler.postDelayed(applyBars, 240);
                }
            }
            return insets;
        });
    }

    void configurationChanged() {
        layoutOverlay(false);
        updatePlayLabels();
    }

    void list(JSONObject packet) {
        if (dirty) return;
        context.getSharedPreferences("keymap_catalog", Context.MODE_PRIVATE).edit()
                .putString("catalog", packet.toString()).apply();
        documents.clear();
        names.clear();
        JSONArray maps = packet.optJSONArray("maps");
        labelsOnly = packet.optBoolean("labelsOnly", true);
        pointerSpeed = (int) Keymap.bound(packet.optInt("pointerSpeed", 100), 50, 300);
        for (int i = 0; maps != null && i < maps.length(); i++) {
            JSONObject entry = maps.optJSONObject(i);
            if (entry == null || !entry.has("document")) continue;
            String mapName = entry.optString("name");
            documents.put(mapName, entry);
            names.add(mapName);
        }
        String preferred = packet.optString("selected", name);
        if (mapAfterSave != null && !pendingSave && root != null
                && (mapAfterSave.isEmpty() || documents.containsKey(mapAfterSave))) {
            String next = mapAfterSave;
            mapAfterSave = null;
            switchMap(next);
        } else {
            mapAfterSave = null;
            String current = documents.containsKey(preferred) ? preferred : "";
            select(current);
            if (root != null) rebuildPanel();
        }
    }

    void saved(JSONObject packet) {
        pendingSave = false;
        if (!packet.optBoolean("ok")) {
            closeOnSaved = false;
            mapAfterSave = null;
            pendingDocument = null;
            String details = packet.optString("error");
            Toast.makeText(context, details.isEmpty() ? context.getString(R.string.save_failed) : details,
                    Toast.LENGTH_LONG).show();
            updateSave();
            return;
        }
        name = packet.optString("name", name);
        revision = packet.optString("revision");
        dirty = !document.toString().equals(pendingDocument);
        pendingDocument = null;
        Toast.makeText(context, R.string.map_saved, Toast.LENGTH_SHORT).show();
        if (closeOnSaved && !dirty) hideEditor();
        else updateSave();
    }

    private void select(String next) {
        name = next;
        JSONObject entry = documents.get(next);
        document = Keymap.fresh();
        revision = "";
        if (entry != null) {
            try {
                document = new JSONObject(entry.optJSONObject("document").toString());
                revision = entry.optString("revision");
            } catch (JSONException ignored) { }
        }
        dirty = false;
        selected = null;
        if (canvas != null) canvas.setDocument(document);
        updatePlayLabels();
    }

    private void updatePlayLabels() {
        Rect bounds = screen();
        String orientation = document.optString("orientation");
        boolean landscape = bounds.width() >= bounds.height();
        boolean visible = !closed && root == null && labelsOnly && !name.isEmpty()
                && (!orientation.equals("landscape") || landscape)
                && (!orientation.equals("portrait") || !landscape)
                && !Keymap.markers(document).isEmpty();
        boolean cursor = softwareCursor && root == null && !closed;
        if (closed) return;
        if (playLabels == null) {
            playLabels = new MarkerCanvas(context, null);
            playLabels.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
            WindowManager.LayoutParams layout = params(-1, -1, false, false);
            layout.flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
            layout.alpha = Build.VERSION.SDK_INT >= 31
                    ? context.getSystemService(android.hardware.input.InputManager.class)
                            .getMaximumObscuringOpacityForTouch() : .8f;
            manager.addView(playLabels, layout);
        }
        playLabels.setVisibility(visible || cursor ? View.VISIBLE : View.INVISIBLE);
        playLabels.setDocument(visible ? document : Keymap.fresh());
        playLabels.drawPointer(cursor, softwareX, softwareY, launcher, typingButton);
    }

    void drawPointer(boolean visible, double x, double y) {
        boolean changed = visible != softwareCursor;
        softwareCursor = visible;
        softwareX = x;
        softwareY = y;
        launcher.invalidate();
        if (typingButton != null) typingButton.invalidate();
        if (changed) {
            updatePlayLabels();
        }
        else if (playLabels != null) playLabels.drawPointer(visible && root == null, x, y, launcher, typingButton);
        if (root != null) root.invalidate();
    }

    void setTypingToggle(boolean available, boolean enabled) {
        typingAvailable = available;
        typingEnabled = enabled;
        updateTypingButton();
    }

    private void updateTypingButton() {
        if (!pointerVisible || !typingAvailable || closed) {
            if (typingButton != null) launcherGroup.removeView(typingButton);
            typingButton = null;
            if (playLabels != null) playLabels.setPointerButtons(launcher, null);
            positionTypingButton();
            return;
        }
        if (typingButton == null) {
            typingButton = new Button(context) {
                @Override protected void onDraw(android.graphics.Canvas canvas) {
                    super.onDraw(canvas);
                    if (typingIcon != null) {
                        int size = dp(19);
                        int x = (getWidth() - size) / 2;
                        int y = (getHeight() - size) / 2;
                        typingIcon.setBounds(x, y, x + size, y + size);
                        typingIcon.draw(canvas);
                    }
                    if (playLabels != null) playLabels.drawPointerOnButton(canvas, this);
                }
            };
            typingButton.setOnTouchListener(buttonDrag());
            EditorStyle.button(typingButton, true);
            typingButton.setPadding(0, 0, 0, 0);
            typingButton.setOnClickListener(view -> {
                JSONObject message = packet("typing");
                Keymap.put(message, "enabled", !typingEnabled);
                connection.send(message);
            });
            LinearLayout.LayoutParams buttonSize = new LinearLayout.LayoutParams(dp(38), dp(38));
            buttonSize.leftMargin = dp(4);
            launcherGroup.addView(typingButton, buttonSize);
            positionTypingButton();
            if (playLabels != null) playLabels.setPointerButtons(launcher, typingButton);
        }
        typingIcon = context.getDrawable(typingEnabled ? R.drawable.ic_keyboard : R.drawable.ic_keyboard_off).mutate();
        typingIcon.setTint(typingButton.getCurrentTextColor());
        typingButton.invalidate();
        typingButton.setContentDescription(context.getString(typingEnabled ? R.string.typing_on : R.string.typing_off));
    }

    private void updateLauncherPosition() {
        if (root != null && launcherGroup.getParent() == root) {
            FrameLayout.LayoutParams position = new FrameLayout.LayoutParams(
                    launcherParams.width, launcherParams.height, Gravity.TOP | Gravity.LEFT);
            position.leftMargin = launcherParams.x;
            position.topMargin = launcherParams.y;
            launcherGroup.setLayoutParams(position);
        } else if (launcherGroup.isAttachedToWindow()) {
            manager.updateViewLayout(launcherGroup, launcherParams);
        }
    }

    private void positionTypingButton() {
        int width = typingButton == null ? dp(38) : dp(80);
        if (launcherParams.width != width) {
            int fromRight = rightLimit() - launcherParams.x;
            launcherParams.width = width;
            if (!left) launcherParams.x = Math.max(leftLimit(), rightLimit() - fromRight);
            if (launcherGroup.isAttachedToWindow()) updateLauncherPosition();
        }
        if (playLabels != null) playLabels.invalidate();
    }

    void setEditorGamePointer(boolean enabled) {
        editorGamePointer = enabled;
        updateEditorPointer();
    }

    private void updateEditorPointer() {
        if (root == null || canvas == null) return;
        if (editorGamePointer && gamePointerIcon == null) {
            android.graphics.Bitmap bitmap = android.graphics.Bitmap.createBitmap(dp(24), dp(24),
                    android.graphics.Bitmap.Config.ARGB_8888);
            MarkerCanvas.paintPointer(new android.graphics.Canvas(bitmap), dp(2), dp(2), dp(18), dp(2));
            gamePointerIcon = android.view.PointerIcon.create(bitmap, dp(2), dp(2));
        }
        canvas.setPointerIcon(editorGamePointer ? gamePointerIcon : null);
        root.setPointerIcon(editorGamePointer ? gamePointerIcon : null);
        launcher.setPointerIcon(editorGamePointer ? gamePointerIcon : null);
    }

    private void open() {
        root = new FrameLayout(context) {
            @Override protected void dispatchDraw(android.graphics.Canvas target) {
                super.dispatchDraw(target);
                if (softwareCursor) {
                    MarkerCanvas.paintPointer(target, (float) (softwareX * getWidth()),
                            (float) (softwareY * getHeight()), dp(18), dp(2));
                }
            }
            @Override public android.view.PointerIcon onResolvePointerIcon(MotionEvent event, int pointerIndex) {
                if (editorGamePointer && gamePointerIcon != null) {
                    return gamePointerIcon;
                }
                return super.onResolvePointerIcon(event, pointerIndex);
            }
            @Override public boolean dispatchKeyEvent(KeyEvent event) {
                if (dialogLayer == null && properties != null && properties.captureKey(event)) return true;
                if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && event.getAction() == KeyEvent.ACTION_UP) {
                    if (dialogLayer != null) dismissDialog();
                    else requestClose();
                    return true;
                }
                return super.dispatchKeyEvent(event);
            }

            @Override public boolean dispatchTouchEvent(MotionEvent event) {
                return captureBindingMouse(event)
                        || super.dispatchTouchEvent(event);
            }

            @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
                return captureBindingMouse(event)
                        || super.dispatchGenericMotionEvent(event);
            }
        };
        root.setLayoutDirection(context.getResources().getConfiguration().getLayoutDirection());
        updateTypingButton();
        updatePlayLabels();
        watchInsets(root);
        root.setClipChildren(false);
        canvas = new MarkerCanvas(context, new MarkerCanvas.Listener() {
            @Override public void selected(Keymap.Marker marker) { showProperties(marker); }
            @Override public void bind() { properties.beginPrimaryBinding(); }
            @Override public void delete(Keymap.Marker marker) { confirmDelete(marker); }
            @Override public void changed() { EditorOverlay.this.changed(); }
        });
        updateEditorPointer();
        canvas.setDocument(document);
        root.addView(canvas, new FrameLayout.LayoutParams(-1, -1));
        root.setOnDragListener((view, event) -> {
            if (event.getAction() == DragEvent.ACTION_DROP && event.getLocalState() instanceof String) {
                add((String) event.getLocalState(), event.getX() / root.getWidth(), event.getY() / root.getHeight());
            }
            return true;
        });
        panel = new LinearLayout(context);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(context.getColor(R.color.surface));
        panel.setElevation(dp(8));
        EditorStyle.space(panel, 6);
        panel.setPadding(dp(8), dp(6), dp(8), dp(6));
        root.addView(panel);
        rebuildPanel();
        layoutOverlay(false);
        panel.setTranslationX((left ? -1 : 1) * panel.getLayoutParams().width * .45f);
        panel.setAlpha(0);
        manager.removeViewImmediate(launcherGroup);
        editorParams = params(-1, -1, false, true);
        root.getViewTreeObserver().addOnGlobalFocusChangeListener((previous, focused) ->
                setEditorFocusable(focused instanceof EditText));
        root.addView(launcherGroup);
        updateLauncherPosition();
        manager.addView(root, editorParams);
        updateTypingButton();
        sendEditing(true);
        panel.animate().translationX(0).alpha(1).setDuration(180).start();
    }

    private boolean captureBindingMouse(MotionEvent event) {
        if (dialogLayer != null || properties == null
                || containsScreenPoint(launcherGroup, (int) event.getRawX(), (int) event.getRawY())) return false;
        int x = (int) event.getRawX(), y = (int) event.getRawY();
        if (containsScreenPoint(mapPicker, x, y) || containsScreenPoint(orientationPicker, x, y)) return false;
        return properties.captureMouse(event);
    }

    private boolean containsScreenPoint(View view, int x, int y) {
        if (view == null) return false;
        Rect bounds = new Rect();
        return view.getGlobalVisibleRect(bounds) && bounds.contains(x, y);
    }

    private void setEditorFocusable(boolean focusable) {
        if (root == null || editorParams == null || !root.isAttachedToWindow()) return;
        int flags = editorParams.flags;
        int next = focusable ? flags & ~WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                : flags | WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE;
        if (flags != next) {
            editorParams.flags = next;
            manager.updateViewLayout(root, editorParams);
        }
    }

    private void rebuildPanel() {
        if (properties != null) properties.cancelBinding();
        panel.removeAllViews();
        ScrollView scroll = new ScrollView(context);
        scroll.setFillViewport(true);
        clipViewport(scroll);
        LinearLayout content = new LinearLayout(context);
        content.setOrientation(LinearLayout.VERTICAL);
        EditorStyle.space(content, 10);
        // The scroll viewport clips content at its edges. Keep room for shadows inside it.
        content.setPadding(dp(7), dp(7), dp(7), dp(10));
        LinearLayout header = new LinearLayout(context);
        swap = button(left ? "→" : "←", () -> {
            left = !left;
            layoutOverlay(true);
        });
        swap.setContentDescription(context.getString(R.string.move_panel));
        header.addView(swap, editorColumn(true));
        header.addView(button(context.getString(R.string.done), this::requestClose),
                new LinearLayout.LayoutParams(0, -2, 1));
        panel.addView(header);
        mapPicker = picker(name.isEmpty() ? context.getString(R.string.no_keymap) : name, this::chooseMap);
        content.addView(mapPicker, new LinearLayout.LayoutParams(-1, -2));

        LinearLayout actions = new LinearLayout(context);
        actions.addView(button(context.getString(R.string.new_map), this::newMap), editorColumn(true));
        Button refresh = button(context.getString(R.string.refresh), () -> {
            if (!dirty) connection.send(packet("list"));
        });
        save = button(context.getString(R.string.save), this::save);
        actions.addView(save, new LinearLayout.LayoutParams(0, -2, 1));
        content.addView(actions);
        content.addView(refresh, new LinearLayout.LayoutParams(-1, -2));

        CheckBox physical = new CheckBox(context);
        physical.setText(R.string.physical);
        physical.setChecked(document.optBoolean("physicalKeys"));
        physical.setOnCheckedChangeListener((v, on) -> {
            Keymap.put(document, "physicalKeys", on);
            changed();
        });
        if (!name.isEmpty()) content.addView(physical);
        CheckBox labels = new CheckBox(context);
        labels.setText(R.string.labels_only);
        labels.setChecked(labelsOnly);
        labels.setOnCheckedChangeListener((v, on) -> {
            labelsOnly = on;
            updatePlayLabels();
            JSONObject message = packet("labels");
            Keymap.put(message, "enabled", on);
            connection.send(message);
        });
        content.addView(labels);
        TextView speedLabel = new TextView(context);
        android.widget.SeekBar speed = new android.widget.SeekBar(context);
        speed.setMax(250);
        speed.setProgress(pointerSpeed - 50);
        speedLabel.setText(context.getString(R.string.pointer_speed_percent, pointerSpeed));
        speed.setOnSeekBarChangeListener(new android.widget.SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(android.widget.SeekBar bar, int progress, boolean fromUser) {
                pointerSpeed = progress + 50;
                speedLabel.setText(context.getString(R.string.pointer_speed_percent, pointerSpeed));
                if (fromUser) {
                    JSONObject message = packet("pointerSpeed");
                    Keymap.put(message, "percent", pointerSpeed);
                    connection.send(message);
                }
            }
            @Override public void onStartTrackingTouch(android.widget.SeekBar bar) {}
            @Override public void onStopTrackingTouch(android.widget.SeekBar bar) {}
        });
        content.addView(speedLabel);
        content.addView(speed);
        scroll.addView(content);
        panel.setClipChildren(true);
        panel.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        int mapControlsStart = content.getChildCount();
        List<String> orientations = java.util.Arrays.asList(context.getString(R.string.both),
                context.getString(R.string.landscape), context.getString(R.string.portrait));
        String[] modes = {"", "landscape", "portrait"};
        String prior = document.optString("orientation");
        int currentMode = Math.max(0, java.util.Arrays.asList(modes).indexOf(prior));
        orientationPicker = picker(orientations.get(currentMode), () ->
            choose(R.string.choose_orientation, orientations,
                    Math.max(0, java.util.Arrays.asList(modes).indexOf(document.optString("orientation"))), position -> {
            if (position == 0) document.remove("orientation");
            else Keymap.put(document, "orientation", modes[position]);
            changed();
            ((Button) orientationPicker).setText(orientations.get(position));
        }));
        content.addView(orientationPicker);
        TextView hint = new TextView(context);
        hint.setText(R.string.controls);
        content.addView(hint);
        for (int i = 0; i < Keymap.TYPES.length; i += 2) {
            LinearLayout row = new LinearLayout(context);
            for (int j = i; j < i + 2; j++) {
                String type = Keymap.TYPES[j];
                Button item = button(Keymap.ICONS[j] + " " + context.getString(Keymap.LABELS[j]), () -> add(type, .5, .5));
                item.setOnLongClickListener(view -> {
                    view.startDragAndDrop(ClipData.newPlainText("", type), canvas.dragShadow(type), type, 0);
                    return true;
                });
                row.addView(item, editorColumn(j == i));
            }
            content.addView(row);
        }
        content.addView(button(context.getString(R.string.advanced), this::showJson));
        mapped = new LinearLayout(context);
        mapped.setOrientation(LinearLayout.VERTICAL);
        EditorStyle.space(mapped, 2);
        content.addView(mapped);
        properties = new PropertyEditor(context, this::changed, enabled -> {
            canvas.setBindingArmed(enabled);
            JSONObject message = packet("binding");
            Keymap.put(message, "enabled", enabled);
            Keymap.put(message, "physical", document.optBoolean("physicalKeys"));
            connection.send(message);
        });
        content.addView(properties);
        if (name.isEmpty()) {
            for (int index = mapControlsStart; index < content.getChildCount(); index++) {
                content.getChildAt(index).setVisibility(View.GONE);
            }
        }
        showProperties(selected);
        refreshMappedControls();
        updateSave();
    }

    private LinearLayout.LayoutParams editorColumn(boolean addGap) {
        LinearLayout.LayoutParams result = new LinearLayout.LayoutParams(0, -2, 1);
        if (addGap) result.setMarginEnd(dp(8));
        return result;
    }

    private void chooseMap() {
        if (pendingSave) return;
        List<String> shown = new ArrayList<>();
        shown.add(context.getString(R.string.no_keymap));
        shown.addAll(names);
        choose(R.string.choose_map, shown, names.indexOf(name) + 1, position -> {
            String chosen = position == 0 ? "" : names.get(position - 1);
            if (chosen.equals(name)) return;
            if (dirty) {
                showDialog(R.string.unsaved_switch, null, R.string.save, () -> {
                    mapAfterSave = chosen;
                    save();
                }, R.string.discard, () -> switchMap(chosen));
            } else {
                switchMap(chosen);
            }
        });
    }

    private void switchMap(String chosen) {
        select(chosen);
        JSONObject message = packet("select");
        Keymap.put(message, "name", name);
        connection.send(message);
        rebuildPanel();
    }

    private void choose(int title, List<String> shown, int current, java.util.function.IntConsumer onSelect) {
        ListView list = new ListView(context);
        clipViewport(list);
        list.setAdapter(new ArrayAdapter<>(context, android.R.layout.simple_list_item_activated_1, shown));
        list.setChoiceMode(ListView.CHOICE_MODE_SINGLE);
        if (current >= 0) {
            list.setItemChecked(current, true);
            list.setSelection(current);
        }
        list.setLayoutParams(new LinearLayout.LayoutParams(-1,
                Math.min(dp(48) * shown.size(), dialogBodyHeight())));
        list.setOnItemClickListener((parent, view, position, id) -> {
            dismissDialog();
            onSelect.accept(position);
        });
        showDialog(title, list, 0, null, 0, null);
    }

    private void refreshMappedControls() {
        mapped.removeAllViews();
        mappedRows.clear();
        TextView heading = new TextView(context);
        heading.setText(R.string.placed_controls);
        heading.setTextColor(context.getColor(R.color.muted));
        heading.setTypeface(null, android.graphics.Typeface.BOLD);
        heading.setPadding(dp(8), dp(8), dp(8), dp(2));
        mapped.addView(heading);
        for (Keymap.Marker marker : Keymap.markers(document)) {
            if (mappedRows.containsKey(marker.control)) continue;
            int kind = marker.kind == 8 ? 6 : marker.kind > 8 ? marker.kind - 1 : marker.kind;
            String label = context.getString(Keymap.LABELS[kind]);
            if (!marker.label.isEmpty()) label += " · " + marker.label;
            TextView row = new TextView(context);
            row.setText(label);
            row.setTextColor(context.getColor(R.color.text));
            row.setMinHeight(dp(32));
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(dp(8), dp(3), dp(8), dp(3));
            android.util.TypedValue background = new android.util.TypedValue();
            context.getTheme().resolveAttribute(android.R.attr.selectableItemBackground, background, true);
            row.setForeground(context.getDrawable(background.resourceId));
            android.graphics.drawable.StateListDrawable selection = new android.graphics.drawable.StateListDrawable();
            selection.addState(new int[]{android.R.attr.state_activated}, EditorStyle.surface(context, R.color.control_surface, 7));
            selection.addState(new int[0], new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));
            row.setBackground(selection);
            row.setFocusable(true);
            row.setOnClickListener(view -> canvas.selectControl(marker.control));
            mapped.addView(row);
            mappedRows.put(marker.control, row);
        }
        updateMappedSelection();
    }

    private void updateMappedSelection() {
        mappedRows.forEach((control, row) -> row.setActivated(selected != null && selected.control == control));
    }

    private void clipViewport(View view) {
        view.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) ->
                v.setClipBounds(new Rect(0, 0, r - l, b - t)));
    }

    private View picker(String value, Runnable action) {
        Button picker = button(value, action);
        picker.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        picker.setMinimumHeight(dp(48));
        picker.setPaddingRelative(dp(26), dp(6), dp(14), dp(6));
        picker.setMaxLines(2);
        picker.setEllipsize(android.text.TextUtils.TruncateAt.END);
        var arrow = context.getDrawable(R.drawable.ic_chevron_down).mutate();
        arrow.setTint(context.getColor(R.color.text));
        arrow.setBounds(0, 0, dp(18), dp(18));
        picker.setCompoundDrawablesRelative(arrow, null, null, null);
        picker.setCompoundDrawablePadding(dp(10));
        return picker;
    }

    private Button button(String label, Runnable action) {
        Button button = new Button(context);
        EditorStyle.button(button, false);
        button.setText(label);
        button.setOnClickListener(view -> action.run());
        return button;
    }

    private void layoutOverlay(boolean animate) {
        refreshGestureInsets();
        if (launcherMotion != null) launcherMotion.cancel();
        int width = screen().width();
        int target = left ? leftLimit() : rightLimit();
        int previousY = launcherParams.y;
        launcherParams.y = launcherTop(target);
        if (root != null) {
            int panelWidth = panelWidth();
            FrameLayout.LayoutParams position = new FrameLayout.LayoutParams(panelWidth, -1,
                    Gravity.TOP | (left ? Gravity.LEFT : Gravity.RIGHT));
            position.setMargins(systemBars.left, systemBars.top, systemBars.right, systemBars.bottom);
            int previous = panel.getLeft();
            panel.setLayoutParams(position);
            updatePanelPadding(panelWidth);
            swap.setText(left ? "→" : "←");
            if (animate) {
                int next = left ? systemBars.left : width - systemBars.right - panelWidth;
                panel.setTranslationX(previous - next);
                panel.animate().translationX(0).setDuration(180);
            }
            int gap = dp(6);
            int panelEdge = left ? systemBars.left + panelWidth : width - systemBars.right - panelWidth;
            target = (int) Keymap.bound(left ? panelEdge + gap : panelEdge - gap - launcherParams.width,
                    leftLimit(), rightLimit());
            launcherParams.y = launcherTop(target);
        }
        if (animate) {
            launcherMotion = android.animation.ValueAnimator.ofInt(launcherParams.x, target);
            launcherMotion.setDuration(180);
            launcherMotion.addUpdateListener(value -> {
                if (launcherGroup.isAttachedToWindow()) {
                    launcherParams.x = (int) value.getAnimatedValue();
                    updateLauncherPosition();
                    positionTypingButton();
                }
            });
            launcherMotion.start();
        } else {
            boolean changed = launcherParams.x != target || previousY != launcherParams.y;
            launcherParams.x = target;
            if (changed && launcherGroup.isAttachedToWindow()) updateLauncherPosition();
            positionTypingButton();
        }
    }

    private int launcherTop(int x) {
        int top = systemBars.top + dp(4);
        if (Build.VERSION.SDK_INT >= 30) {
            var cutout = manager.getCurrentWindowMetrics().getWindowInsets().getDisplayCutout();
            if (cutout != null) {
                Rect button = new Rect(x, top, x + launcherParams.width, top + launcherParams.height);
                for (Rect obstruction : cutout.getBoundingRects()) {
                    if (Rect.intersects(button, obstruction)) top = Math.max(top, obstruction.bottom + dp(4));
                }
            }
        }
        return top;
    }

    private void updatePanelPadding(int width) {
        int padding = dp(8);
        int safeLeft = 0, safeRight = 0, safeTop = 0;
        if (Build.VERSION.SDK_INT >= 30) {
            var cutout = manager.getCurrentWindowMetrics().getWindowInsets().getDisplayCutout();
            if (cutout != null) {
                int x = left ? systemBars.left : screen().width() - systemBars.right - width;
                Rect header = new Rect(x, systemBars.top, x + width, systemBars.top + dp(54));
                for (Rect obstruction : cutout.getBoundingRects()) {
                    if (!Rect.intersects(header, obstruction)) continue;
                    if (obstruction.left <= x && obstruction.height() > obstruction.width()) {
                        safeLeft = Math.max(safeLeft, obstruction.right - x);
                    } else if (obstruction.right >= x + width && obstruction.height() > obstruction.width()) {
                        safeRight = Math.max(safeRight, x + width - obstruction.left);
                    } else {
                        safeTop = Math.max(safeTop, obstruction.bottom - systemBars.top);
                    }
                }
            }
        }
        panel.setPadding(padding + safeLeft, dp(6) + safeTop, padding + safeRight, dp(6));
    }

    private int panelWidth() {
        Rect bounds = screen();
        int available = Math.max(1, bounds.width() - systemBars.left - systemBars.right);
        return bounds.width() > bounds.height()
                ? Math.min(dp(270), Math.max(1, available * 42 / 100))
                : Math.min(dp(350), Math.max(1, available / 2));
    }

    private void add(String type, double x, double y) {
        JSONObject node = Keymap.add(document, type, x, y);
        if (node == null) {
            Toast.makeText(context, R.string.wheel_no_space, Toast.LENGTH_SHORT).show();
            return;
        }
        canvas.selectControl(node);
        refreshMappedControls();
        changed();
    }

    private void showProperties(Keymap.Marker marker) {
        selected = marker;
        updateMappedSelection();
        properties.showProperties(document, marker, canvas, () -> {
            changed();
            canvas.selectControl(marker.control);
        }, () -> confirmDelete(marker));
    }

    void bindKey(String key) {
        if (root != null && dialogLayer == null) properties.bindKey(key);
    }

    private void confirmDelete(Keymap.Marker marker) {
        showDialog(R.string.delete_control, null, R.string.delete_control, () -> delete(marker), 0, null);
    }

    private void delete(Keymap.Marker marker) {
        JSONObject node = marker.control;
        if (marker.kind == 8) {
            node.remove("smallEyes");
        } else if (node == document.optJSONObject("mouseMoveMap")) {
            document.remove("mouseMoveMap");
        } else {
            JSONArray nodes = Keymap.nodes(document);
            for (int i = 0; i < nodes.length(); i++) {
                if (nodes.optJSONObject(i) == node) {
                    nodes.remove(i);
                    break;
                }
            }
        }
        canvas.setDocument(document);
        showProperties(null);
        refreshMappedControls();
        changed();
    }

    private void showDialog(int title, View content, int positive, Runnable confirm, int negative, Runnable discard) {
        dismissDialog();
        properties.cancelBinding();
        dialogLayer = new FrameLayout(context);
        dialogLayer.setClipChildren(true);
        dialogLayer.setElevation(dp(20));
        dialogLayer.setBackgroundColor(0x94000000);
        dialogLayer.setClickable(true);
        LinearLayout card = new LinearLayout(context);
        card.setOrientation(LinearLayout.VERTICAL);
        EditorStyle.space(card, 12);
        card.setElevation(dp(16));
        card.setBackground(EditorStyle.surface(context, R.color.card, 18));
        int padding = dp(16);
        card.setPadding(padding, padding, padding, padding);
        TextView heading = new TextView(context);
        heading.setText(title);
        heading.setTextSize(20);
        heading.setTextColor(context.getColor(R.color.text));
        card.addView(heading);
        if (content != null) {
            if (content.getLayoutParams() == null) content.setLayoutParams(new LinearLayout.LayoutParams(-1, -2));
            card.addView(content);
        }
        LinearLayout actions = new LinearLayout(context);
        EditorStyle.space(actions, 8);
        actions.addView(button(context.getString(R.string.cancel), this::dismissDialog), new LinearLayout.LayoutParams(0, dp(44), 1));
        if (discard != null) {
            Button discardButton = button(context.getString(negative), () -> {
                dismissDialog();
                discard.run();
            });
            card.addView(discardButton, new LinearLayout.LayoutParams(-1, -2));
        }
        if (confirm != null) {
            Button accept = button(context.getString(positive), () -> {
                dismissDialog();
                confirm.run();
            });
            EditorStyle.button(accept, true);
            actions.addView(accept, new LinearLayout.LayoutParams(0, dp(44), 1));
        }
        card.addView(actions);
        int usableWidth = screen().width() - systemBars.left - systemBars.right;
        dialogLayer.addView(card, new FrameLayout.LayoutParams(Math.max(1, Math.min(usableWidth - dp(32), dp(420))), -2,
                Gravity.CENTER));
        FrameLayout.LayoutParams safeArea = new FrameLayout.LayoutParams(-1, -1);
        safeArea.setMargins(systemBars.left, systemBars.top, systemBars.right, systemBars.bottom);
        root.addView(dialogLayer, safeArea);
        launcherGroup.setVisibility(View.INVISIBLE);
        dialogLayer.setFocusableInTouchMode(true);
        dialogLayer.requestFocus();
    }

    private int dialogBodyHeight() {
        int usable = screen().height() - systemBars.top - systemBars.bottom;
        return Math.max(1, Math.min(dp(340), Math.min(usable / 2, usable - dp(140))));
    }

    private void dismissDialog() {
        if (dialogLayer == null) return;
        View focused = dialogLayer.findFocus();
        if (focused != null) {
            context.getSystemService(android.view.inputmethod.InputMethodManager.class)
                    .hideSoftInputFromWindow(focused.getWindowToken(), 0);
        }
        root.removeView(dialogLayer);
        dialogLayer = null;
        launcherGroup.setVisibility(pointerVisible ? View.VISIBLE : View.INVISIBLE);
    }

    private void newMap() {
        if (dirty) return;
        EditText input = new EditText(context) {
            private boolean shown;
            @Override public void onWindowFocusChanged(boolean hasWindowFocus) {
                super.onWindowFocusChanged(hasWindowFocus);
                if (hasWindowFocus && hasFocus() && !shown) {
                    shown = true;
                    post(() -> context.getSystemService(android.view.inputmethod.InputMethodManager.class)
                            .showSoftInput(this, android.view.inputmethod.InputMethodManager.SHOW_IMPLICIT));
                }
            }
        };
        input.setSingleLine(true);
        showDialog(R.string.map_name, input, R.string.new_map, () -> {
                    String value = input.getText().toString().trim();
                    if (value.isEmpty() || value.contains("/") || value.contains("\\")) return;
                    String fileName = value.endsWith(".json") ? value : value + ".json";
                    if (documents.containsKey(fileName)) return;
                    select(fileName);
                    changed();
                    rebuildPanel();
                }, 0, null);
        setEditorFocusable(true);
        input.requestFocus();
    }

    private void showJson() {
        EditText input = new EditText(context);
        input.setText(document.toString());
        input.setGravity(Gravity.TOP | Gravity.START);
        input.setInputType(android.text.InputType.TYPE_CLASS_TEXT
                | android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE | android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        input.setTypeface(android.graphics.Typeface.MONOSPACE);
        input.setVerticalScrollBarEnabled(true);
        input.setLayoutParams(new LinearLayout.LayoutParams(-1, dialogBodyHeight()));
        clipViewport(input);
        showDialog(R.string.advanced, input, R.string.done, () -> {
                    try {
                        JSONObject next = new JSONObject(input.getText().toString());
                        if (!next.has("switchKey") || next.optJSONArray("keyMapNodes") == null) throw new JSONException("Invalid map");
                        document = next;
                        selected = null;
                        canvas.setDocument(document);
                        changed();
                        rebuildPanel();
                    } catch (JSONException error) {
                        Toast.makeText(context, R.string.invalid_value, Toast.LENGTH_SHORT).show();
                    }
                }, 0, null);
    }

    private void changed() {
        dirty = true;
        canvas.invalidate();
        updateSave();
    }

    private void updateSave() {
        if (save != null) save.setEnabled(dirty && !pendingSave && !name.isEmpty());
        if (mapPicker != null) mapPicker.setEnabled(!pendingSave);
    }

    private void save() {
        if (pendingSave || name.isEmpty()) return;
        View focus = root.findFocus();
        if (focus != null) focus.clearFocus();
        pendingSave = true;
        pendingDocument = document.toString();
        updateSave();
        JSONObject message = packet("save");
        Keymap.put(message, "name", name);
        Keymap.put(message, "revision", revision);
        Keymap.put(message, "document", document);
        connection.send(message);
    }

    private void requestClose() {
        if (pendingSave || closing) return;
        View focus = root.findFocus();
        if (focus != null) focus.clearFocus();
        if (!dirty) {
            hideEditor();
            return;
        }
        showDialog(R.string.unsaved, null, R.string.save, () -> {
                    closeOnSaved = true;
                    save();
                }, R.string.discard, () -> {
                    discardOnClose = true;
                    hideEditor();
                });
    }

    private void hideEditor() {
        if (root == null || closing) return;
        closing = true;
        panel.animate().translationX((left ? -1 : 1) * panel.getWidth() * .45f)
                .alpha(0).setDuration(180).withEndAction(this::removeEditor).start();
    }

    private void removeEditor() {
        if (root == null) return;
        dismissDialog();
        panel.animate().cancel();
        root.removeView(launcherGroup);
        manager.removeView(root);
        root = null;
        if (!closed) {
            refreshGestureInsets();
            launcherParams.x = left ? leftLimit() : rightLimit();
            launcherParams.y = launcherTop(launcherParams.x);
            manager.addView(launcherGroup, launcherParams);
        }
        editorParams = null;
        canvas = null;
        if (discardOnClose) select(name);
        discardOnClose = false;
        properties = null;
        mapped = null;
        mappedRows.clear();
        save = null;
        mapPicker = null;
        orientationPicker = null;
        closeOnSaved = false;
        mapAfterSave = null;
        closing = false;
        sendEditing(false);
        layoutOverlay(false);
        updatePlayLabels();
        updateTypingButton();
    }

    private void sendEditing(boolean active) {
        JSONObject message = packet("editing");
        Keymap.put(message, "enabled", active);
        connection.send(message);
    }

    static JSONObject packet(String operation) {
        JSONObject message = new JSONObject();
        Keymap.put(message, "op", operation);
        return message;
    }

    @Override public void close() {
        closed = true;
        updateTypingButton();
        handler.removeCallbacks(applyBars);
        removeEditor();
        if (playLabels != null) {
            manager.removeViewImmediate(playLabels);
            playLabels = null;
        }
        if (launcherMotion != null) launcherMotion.cancel();
        if (launcherGroup.isAttachedToWindow()) manager.removeView(launcherGroup);
    }
}
