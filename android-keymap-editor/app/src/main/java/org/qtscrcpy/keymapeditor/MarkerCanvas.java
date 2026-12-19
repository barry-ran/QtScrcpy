package org.qtscrcpy.keymapeditor;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.Point;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.ViewConfiguration;
import java.util.List;
import org.json.JSONObject;

final class MarkerCanvas extends View {
    private static final int LEFT = 1, TOP = 2, RIGHT = 4, BOTTOM = 8;
    interface Listener {
        void selected(Keymap.Marker marker);
        void changed();
        void bind();
        void delete(Keymap.Marker marker);
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint lookGuide = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final ScaleGestureDetector scale;
    private final Listener listener;
    private JSONObject document = Keymap.fresh();
    private Keymap.Marker selected;
    private JSONObject recordingPoint;
    private float dragOffsetX;
    private float dragOffsetY;
    private boolean resized;
    private JSONObject lastTap;
    private long lastTapTime;
    private boolean moved;
    private boolean deletePressed;
    private int resizeEdges;
    private final RectF resizeStart = new RectF();
    private float resizeX, resizeY;
    private boolean draggingSprint;
    private float wheelRemainder;
    private boolean pointerDrawn;
    private float pointerX, pointerY;

    private View pointerLauncher, pointerTyping;
    private final int[] pointerOrigin = new int[2];
    private final int[] buttonOrigin = new int[2];

    void drawPointer(boolean visible, double x, double y, View launcher, View typing) {
        pointerDrawn = visible;
        pointerX = (float) x;
        pointerY = (float) y;
        setPointerButtons(launcher, typing);
    }

    void setPointerButtons(View launcher, View typing) {
        pointerLauncher = launcher;
        pointerTyping = typing;
        invalidate();
    }

    void drawPointerOnButton(Canvas canvas, View button) {
        if (!pointerDrawn || !isShown()) return;
        getLocationOnScreen(pointerOrigin);
        button.getLocationOnScreen(buttonOrigin);
        paintPointer(canvas, pointerX * getWidth() + pointerOrigin[0] - buttonOrigin[0],
                pointerY * getHeight() + pointerOrigin[1] - buttonOrigin[1],
                EditorStyle.dp(getContext(), 18), EditorStyle.dp(getContext(), 2));
    }

    private void clipPointerUnderButton(Canvas canvas, View button) {
        if (button == null || !button.isShown() || !button.isAttachedToWindow()) return;
        button.getLocationOnScreen(buttonOrigin);
        int x = buttonOrigin[0] - pointerOrigin[0];
        int y = buttonOrigin[1] - pointerOrigin[1];
        canvas.clipOutRect(x, y, x + button.getWidth(), y + button.getHeight());
    }

    MarkerCanvas(Context context, Listener listener) {
        super(context);
        this.listener = listener;
        paint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        paint.setTextAlign(Paint.Align.CENTER);
        lookGuide.setColor(0xff78af87);
        lookGuide.setStyle(Paint.Style.STROKE);
        lookGuide.setStrokeWidth(EditorStyle.dp(context, 3));
        lookGuide.setPathEffect(new DashPathEffect(new float[]{
                EditorStyle.dp(context, 7), EditorStyle.dp(context, 4)}, 0));
        scale = new ScaleGestureDetector(context, new ScaleGestureDetector.SimpleOnScaleGestureListener() {
            @Override public boolean onScale(ScaleGestureDetector detector) {
                if (selected == null) return false;
                float factor = detector.getScaleFactor();
                JSONObject area = selected.visual.optJSONObject("touchArea");
                if (Keymap.wheelZone(selected.control)) {
                    RectF bounds = Keymap.wheelBounds(selected.control);
                    Keymap.moveWheelZone(document, selected.control, Keymap.wheelBounds(bounds.centerX(), bounds.centerY(),
                            Keymap.bound(bounds.width() * factor, .02, 1), Keymap.bound(bounds.height() * factor, .02, 1)));
                } else if (selected.kind == 6 && area != null) {
                    RectF bounds = lookBounds(selected);
                    Keymap.moveArea(area, Keymap.bound(bounds.width() * factor / getWidth(), minLookWidth(), 1),
                            Keymap.bound(bounds.height() * factor / getHeight(), minLookHeight(), 1));
                } else {
                    Keymap.put(Keymap.child(selected.visual, "editorVisual"), "scale",
                            Keymap.bound(selected.scale() * factor, .5, 2));
                }
                resized = true;
                listener.changed();
                invalidate();
                return true;
            }
        });
        scale.setQuickScaleEnabled(false);
    }

    void setDocument(JSONObject next) {
        wheelRemainder = 0;
        document = next;
        selected = null;
        recordingPoint = null;
        lastTap = null;
        invalidate();
    }

    @Override public boolean onGenericMotionEvent(MotionEvent event) {
        if (listener == null || selected == null || event.getActionMasked() != MotionEvent.ACTION_SCROLL
                || !event.isFromSource(android.view.InputDevice.SOURCE_MOUSE)
                || event.getButtonState() != 0 || resizeEdges != 0 || draggingSprint) {
            return super.onGenericMotionEvent(event);
        }
        RectF area = lookBounds(selected);
        wheelRemainder += event.getAxisValue(MotionEvent.AXIS_VSCROLL);
        int steps = (int) wheelRemainder;
        wheelRemainder -= steps;
        if (steps == 0) return true;
        if (Keymap.wheelZone(selected.control)) {
            RectF bounds = Keymap.wheelBounds(selected.control);
            double factor = Keymap.bound(Math.pow(1.05, steps), Math.max(.02 / bounds.width(), .02 / bounds.height()), Math.min(1 / bounds.width(), 1 / bounds.height()));
            Keymap.moveWheelZone(document, selected.control, Keymap.wheelBounds(bounds.centerX(), bounds.centerY(),
                    bounds.width() * factor, bounds.height() * factor));
        } else if (area != null) {
            double w = area.width() / getWidth(), h = area.height() / getHeight();
            double minimum = Math.max(minLookWidth() / w, minLookHeight() / h);
            double maximum = Math.min(1 / w, 1 / h);
            double factor = Keymap.bound(Math.pow(1.05, steps), Math.min(1, minimum), Math.max(1, maximum));
            Keymap.moveArea(selected.visual.optJSONObject("touchArea"),
                    w * factor, h * factor);
        } else {
            Keymap.put(Keymap.child(selected.visual, "editorVisual"), "scale",
                    Keymap.bound(selected.scale() + steps * .05, .5, 2));
        }
        listener.changed();
        listener.selected(selected);
        invalidate();
        return true;
    }

    void setBindingArmed(boolean armed) {
        recordingPoint = armed && selected != null ? selected.point : null;
        invalidate();
    }

    void selectControl(JSONObject node) {
        for (Keymap.Marker marker : Keymap.markers(document)) {
            if (marker.control == node) {
                selected = marker;
                invalidate();
                listener.selected(marker);
                return;
            }
        }
    }

    private float x(Keymap.Marker marker) {
        return (Keymap.wheelZone(marker.control) ? Keymap.wheelBounds(marker.control).centerX()
                : (float) marker.point.optDouble("x", .5)) * getWidth();
    }
    private float y(Keymap.Marker marker) {
        return (Keymap.wheelZone(marker.control) ? Keymap.wheelBounds(marker.control).centerY()
                : (float) marker.point.optDouble("y", .5)) * getHeight();
    }

    private float radius(Keymap.Marker marker) {
        if (marker.kind == 5) return (float) sprintRing(marker);
        double shortSide = Math.min(getWidth(), getHeight());
        double reference = document.optDouble("touchReferenceShortSide", 0);
        double base = reference >= 1
                ? Keymap.bound(reference * .084, 34, 70) * shortSide / reference
                : shortSide * .084;
        return (float) (base * marker.scale() * (marker.kind == 8 ? .37 : .5));
    }

    private RectF lookBounds(Keymap.Marker marker) {
        if (Keymap.wheelZone(marker.control)) {
            RectF bounds = Keymap.wheelBounds(marker.control);
            return new RectF(bounds.left * getWidth(), bounds.top * getHeight(),
                    bounds.right * getWidth(), bounds.bottom * getHeight());
        }
        JSONObject area = marker.kind == 6 ? marker.visual.optJSONObject("touchArea") : null;
        if (area == null) return null;
        float w = (float) Keymap.bound(area.optDouble("width", .16), minLookWidth(), 1) * getWidth();
        float h = (float) Keymap.bound(area.optDouble("height", .16), minLookHeight(), 1) * getHeight();
        float left = (float) Keymap.bound(x(marker) - w / 2, 0, getWidth() - w);
        float top = (float) Keymap.bound(y(marker) - h / 2, 0, getHeight() - h);
        return new RectF(left, top, left + w, top + h);
    }

    double minLookWidth() { return Math.min(1, Math.max(.02, EditorStyle.dp(getContext(), 80) / (double) Math.max(1, getWidth()))); }
    double minLookHeight() { return Math.min(1, Math.max(.02, EditorStyle.dp(getContext(), 80) / (double) Math.max(1, getHeight()))); }

    // Normalized sprint gap and legacy migration mirror keymapjoystickgeometry.h.
    private double sprintRing(Keymap.Marker marker) { return Math.min(getWidth(), getHeight()) * .12 * marker.scale(); }
    private float sprintHandleRadius() { return (float) (Math.min(getWidth(), getHeight()) * .02835); }
    double maxSprintGap(Keymap.Marker marker) {
        double ring = sprintRing(marker);
        return ring > 0 ? Math.max(0, (y(marker) - ring - 2 * sprintHandleRadius()) / ring) : 0;
    }
    double sprintGap(Keymap.Marker marker, JSONObject sprint) {
        double ring = sprintRing(marker);
        if (ring <= 0) return 0;
        double gap = sprint.optDouble("gap", -1);
        if (gap < 0) {
            double limit = Math.min(ring, y(marker));
            double start = Math.min(limit, ring * .1);
            double fraction = sprint.optDouble("radiusFraction", -1);
            double requested = fraction >= 0 ? ring * fraction
                    : Math.max(0, marker.control.optDouble("upOffset", 0)) * getHeight() * sprint.optDouble("multiplier", 1.8);
            gap = (Keymap.bound(requested, start, limit) - start) / ring;
        }
        return Keymap.bound(gap, 0, maxSprintGap(marker));
    }
    double sprintRingPixels(Keymap.Marker marker) { return sprintRing(marker); }
    private float sprintY(Keymap.Marker marker, JSONObject sprint) {
        return (float) Math.max(Math.min(y(marker), sprintHandleRadius()),
                y(marker) - sprintRing(marker) * (1 + sprintGap(marker, sprint)) - sprintHandleRadius());
    }

    private int edgesAt(RectF bounds, float x, float y) {
        float margin = EditorStyle.dp(getContext(), 12);
        if (x < bounds.left - margin || x > bounds.right + margin
                || y < bounds.top - margin || y > bounds.bottom + margin) return 0;
        float dx = Math.min(margin, bounds.width() / 3);
        float dy = Math.min(margin, bounds.height() / 3);
        int edges = x <= bounds.left + dx ? LEFT : x >= bounds.right - dx ? RIGHT : 0;
        return edges | (y <= bounds.top + dy ? TOP : y >= bounds.bottom - dy ? BOTTOM : 0);
    }

    @Override public PointerIcon onResolvePointerIcon(MotionEvent event, int pointerIndex) {
        if (listener == null) return super.onResolvePointerIcon(event, pointerIndex);
        float x = event.getX(pointerIndex), y = event.getY(pointerIndex);
        if (selected != null && deleteBounds(selected).contains(x, y)) {
            return PointerIcon.getSystemIcon(getContext(), PointerIcon.TYPE_HAND);
        }
        for (Keymap.Marker marker : hitOrder()) {
            RectF bounds = lookBounds(marker);
            if (bounds == null) {
                if (Math.hypot(x - x(marker), y - y(marker)) <= radius(marker)) {
                    return PointerIcon.getSystemIcon(getContext(), PointerIcon.TYPE_ALL_SCROLL);
                }
                continue;
            }
            int edges = edgesAt(bounds, x, y);
            int horizontal = edges & (LEFT | RIGHT), vertical = edges & (TOP | BOTTOM);
            int icon;
            if (horizontal != 0 && vertical != 0) {
                icon = ((edges & LEFT) != 0) == ((edges & TOP) != 0)
                        ? PointerIcon.TYPE_TOP_LEFT_DIAGONAL_DOUBLE_ARROW
                        : PointerIcon.TYPE_TOP_RIGHT_DIAGONAL_DOUBLE_ARROW;
            } else if (horizontal != 0) icon = PointerIcon.TYPE_HORIZONTAL_DOUBLE_ARROW;
            else if (vertical != 0) icon = PointerIcon.TYPE_VERTICAL_DOUBLE_ARROW;
            else if (bounds.contains(x, y)) icon = PointerIcon.TYPE_ALL_SCROLL;
            else continue;
            return PointerIcon.getSystemIcon(getContext(), icon);
        }
        return super.onResolvePointerIcon(event, pointerIndex);
    }

    private List<Keymap.Marker> hitOrder() {
        List<Keymap.Marker> markers = Keymap.markers(document);
        java.util.Collections.reverse(markers);
        markers.sort(java.util.Comparator.comparingInt(marker -> lookBounds(marker) == null ? 0
                : selected != null && marker.point == selected.point ? 1 : 2));
        return markers;
    }

    private void resizeLook(float x, float y) {
        RectF bounds = new RectF(resizeStart);
        boolean wheel = Keymap.wheelZone(selected.control);
        float minWidth = Math.min(bounds.width(), (float) (getWidth() * minLookWidth()));
        float minHeight = Math.min(bounds.height(), (float) (getHeight() * minLookHeight()));
        if ((resizeEdges & LEFT) != 0) bounds.left = (float) Keymap.bound(bounds.left + x - resizeX, 0, bounds.right - minWidth);
        if ((resizeEdges & RIGHT) != 0) bounds.right = (float) Keymap.bound(bounds.right + x - resizeX, bounds.left + minWidth, getWidth());
        if ((resizeEdges & TOP) != 0) bounds.top = (float) Keymap.bound(bounds.top + y - resizeY, 0, bounds.bottom - minHeight);
        if ((resizeEdges & BOTTOM) != 0) bounds.bottom = (float) Keymap.bound(bounds.bottom + y - resizeY, bounds.top + minHeight, getHeight());
        if (wheel) {
            Keymap.moveWheelZone(document, selected.control, new RectF(bounds.left / getWidth(), bounds.top / getHeight(),
                    bounds.right / getWidth(), bounds.bottom / getHeight()));
        } else {
            Keymap.moveArea(selected.visual.optJSONObject("touchArea"), bounds.width() / getWidth(), bounds.height() / getHeight());
            Keymap.move(selected.point, bounds.centerX() / getWidth(), bounds.centerY() / getHeight());
        }
        listener.changed();
        invalidate();
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        List<Keymap.Marker> markers = Keymap.markers(document);
        if (listener != null) drawLookLink(canvas, markers);
        for (Keymap.Marker marker : markers) {
            float x = x(marker), y = y(marker), r = radius(marker);
            if (listener == null) {
                if (marker.kind == 5) drawDirectionKeys(canvas, marker, x, y, r);
                else if (!marker.label.isEmpty()) drawPlayLabel(canvas, marker.label, x, y, r * .73f, r * 2);
                continue;
            }
            JSONObject sprint = marker.kind == 5 ? marker.control.optJSONObject("sprint") : null;
            if (sprint != null && sprint.optBoolean("enabled") && y > sprintHandleRadius()) {
                float handleY = sprintY(marker, sprint);
                paint.setColor(0xff78af87);
                paint.setStrokeWidth(EditorStyle.dp(getContext(), 2));
                paint.setStyle(Paint.Style.FILL);
                float start = y - r;
                float end = handleY + sprintHandleRadius();
                if (end < start) canvas.drawLine(x, start, x, end, paint);
                canvas.drawCircle(x, handleY, sprintHandleRadius(), paint);
                paint.setColor(0xff16212b);
                drawCentered(canvas, sprint.optString("key", "Key_Shift").replace("Key_", ""), x, handleY,
                        sprintHandleRadius() * .8f, sprintHandleRadius() * 1.65f);
            }
            RectF bounds = lookBounds(marker);
            if (bounds != null) {
                canvas.drawRect(bounds, lookGuide);
                if (selected != null && selected.point == marker.point) {
                    paint.setColor(lookGuide.getColor());
                    paint.setStyle(Paint.Style.FILL);
                    float handle = EditorStyle.dp(getContext(), 3);
                    for (float hx : new float[]{bounds.left, bounds.centerX(), bounds.right}) {
                        for (float hy : new float[]{bounds.top, bounds.centerY(), bounds.bottom}) {
                            if (hx != bounds.centerX() || hy != bounds.centerY()) canvas.drawCircle(hx, hy, handle, paint);
                        }
                    }
                }
            }
            drawMarker(canvas, marker, x, y, r);
        }
        if (pointerDrawn) {
            int layer = canvas.save();
            getLocationOnScreen(pointerOrigin);
            clipPointerUnderButton(canvas, pointerLauncher);
            clipPointerUnderButton(canvas, pointerTyping);
            paintPointer(canvas, pointerX * getWidth(), pointerY * getHeight(),
                    EditorStyle.dp(getContext(), 18), EditorStyle.dp(getContext(), 2));
            canvas.restoreToCount(layer);
        }
        if (selected != null) {
            RectF bounds = deleteBounds(selected);
            paint.setColor(0xff873944);
            canvas.drawOval(bounds, paint);
            paint.setColor(0xffffffff);
            drawCentered(canvas, "×", bounds.centerX(), bounds.centerY(), bounds.width() * .8f, bounds.width());
        }
    }

    static void paintPointer(Canvas canvas, float x, float y, float size, float stroke) {
        android.graphics.Path arrow = new android.graphics.Path();
        arrow.moveTo(x, y);
        arrow.lineTo(x, y + size);
        arrow.lineTo(x + size * .36f, y + size * .68f);
        arrow.lineTo(x + size * .78f, y + size * .68f);
        arrow.close();
        Paint pointer = new Paint(Paint.ANTI_ALIAS_FLAG);
        pointer.setStyle(Paint.Style.STROKE);
        pointer.setStrokeWidth(stroke);
        pointer.setColor(0xff151515);
        canvas.drawPath(arrow, pointer);
        pointer.setStyle(Paint.Style.FILL);
        pointer.setColor(0xffffffff);
        canvas.drawPath(arrow, pointer);
    }

    private void drawLookLink(Canvas canvas, List<Keymap.Marker> markers) {
        Keymap.Marker look = null;
        for (Keymap.Marker marker : markers) {
            if (marker.kind == 6) look = marker;
            if (marker.kind != 8 || look == null || look.control != marker.control) continue;
            float fromX = x(look), fromY = y(look);
            float dx = x(marker) - fromX, dy = y(marker) - fromY;
            float distance = (float) Math.hypot(dx, dy);
            float start = radius(look), end = distance - radius(marker);
            if (end > start) {
                canvas.drawLine(fromX + dx * start / distance, fromY + dy * start / distance,
                        fromX + dx * end / distance, fromY + dy * end / distance, lookGuide);
            }
        }
    }

    private void drawPlayLabel(Canvas canvas, String label, float x, float y, float size, float width) {
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(EditorStyle.dp(getContext(), 2));
        paint.setColor(0xff13201b);
        drawCentered(canvas, label, x, y, size, width);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0xffffffff);
        drawCentered(canvas, label, x, y, size, width);
    }

    private void drawDirectionKeys(Canvas canvas, Keymap.Marker marker, float x, float y, float r) {
        for (int i = 0; i < Keymap.DIRECTION_KEYS.length; i++) {
            String key = marker.control.optString(Keymap.DIRECTION_KEYS[i]).replace("Key_", "");
            float dx = i < 2 ? (i == 0 ? -.52f : .52f) * r : 0;
            float dy = i >= 2 ? (i == 2 ? -.53f : .53f) * r : 0;
            if (listener == null) drawPlayLabel(canvas, key, x + dx, y + dy, .32f * r, .72f * r);
            else drawCentered(canvas, key, x + dx, y + dy, .32f * r, .72f * r);
        }
    }

    private RectF deleteBounds(Keymap.Marker marker) {
        float r = radius(marker);
        float size = EditorStyle.dp(getContext(), 23);
        RectF look = lookBounds(marker);
        if (look != null) {
            float gap = EditorStyle.dp(getContext(), 4);
            float right = look.right + gap;
            float above = look.top - size - gap;
            if (right + size <= getWidth()) return new RectF(right, look.top, right + size, look.top + size);
            if (above >= 0) return new RectF(look.right - size, above, look.right, above + size);
            float left = look.left - size - gap;
            if (left >= 0) return new RectF(left, look.top, left + size, look.top + size);
            float below = look.bottom + gap;
            if (below + size <= getHeight()) return new RectF(look.right - size, below, look.right, below + size);
            return new RectF();
        }
        float left = Math.max(0, Math.min(getWidth() - size, x(marker) + r * .65f));
        float top = Math.max(0, Math.min(getHeight() - size, y(marker) - r * .65f - size));
        return new RectF(left, top, left + size, top + size);
    }

    View.DragShadowBuilder dragShadow(String type) {
        JSONObject sample = Keymap.fresh();
        Keymap.add(sample, type, .5, .5);
        List<Keymap.Marker> markers = Keymap.markers(sample);
        if (markers.isEmpty()) return new View.DragShadowBuilder(this);
        Keymap.Marker marker = markers.get(0);
        float radius = radius(marker);
        int size = Math.max(1, (int) Math.ceil(radius * 2 + 4));
        return new View.DragShadowBuilder(this) {
            @Override public void onProvideShadowMetrics(Point dimensions, Point touch) {
                dimensions.set(size, size);
                touch.set(size / 2, size / 2);
            }
            @Override public void onDrawShadow(Canvas canvas) {
                drawMarker(canvas, marker, size / 2f, size / 2f, radius);
            }
        };
    }

    private void drawMarker(Canvas canvas, Keymap.Marker marker, float x, float y, float r) {
            boolean recording = recordingPoint == marker.point;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(recording ? 0xffffe2a8 : 0xffedf2f2);
            paint.setAlpha((int) (255 * Keymap.bound(marker.visual.optDouble("opacity", 1), .1, 1)));
            canvas.drawCircle(x, y, r, paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(recording ? EditorStyle.dp(getContext(), 3)
                    : selected != null && selected.point == marker.point ? 4 : 2);
            paint.setColor(recording ? 0xffa25b10
                    : selected != null && selected.point == marker.point ? 0xff487d59 : 0xff43525f);
            canvas.drawCircle(x, y, r, paint);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0xff16212b);
            if (marker.kind == 5) {
                drawDirectionKeys(canvas, marker, x, y, r);
            } else {
                String icon = marker.kind == 8 ? "◉" : Keymap.ICONS[marker.kind > 8 ? marker.kind - 1 : marker.kind];
                String binding = (marker.kind == 8 ? marker.visual : marker.control).optString("key");
                if ("LeftButton".equals(binding) || "RightButton".equals(binding)) {
                    float cy = y - .23f * r;
                    paint.setStyle(Paint.Style.STROKE);
                    paint.setStrokeWidth(Math.max(1, .065f * r));
                    canvas.drawRoundRect(x - .32f*r, cy - .37f*r, x + .32f*r, cy + .37f*r,
                            .21f*r, .21f*r, paint);
                    canvas.drawLine(x - .31f*r, cy, x + .31f*r, cy, paint);
                    canvas.drawLine(x, cy - .36f*r, x, cy, paint);
                    paint.setStyle(Paint.Style.FILL);
                    float side = "LeftButton".equals(binding) ? -.16f : .16f;
                    canvas.drawCircle(x + side*r, cy - .16f*r, .085f*r, paint);
                } else {
                    drawCentered(canvas, icon, x, y - (marker.label.isEmpty() ? 0 : .25f) * r,
                            .7f * r, 1.4f * r);
                }
                drawCentered(canvas, marker.label, x, y + .47f * r, .46f * r, 1.42f * r);
            }
    }

    private void drawCentered(Canvas canvas, String text, float x, float y, float size, float width) {
        paint.setTextSize(size);
        float measured = paint.measureText(text);
        if (measured > width) paint.setTextSize(size * width / measured);
        canvas.drawText(text, x, y - (paint.ascent() + paint.descent()) / 2, paint);
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        if (listener == null) return false;
        if (resizeEdges == 0 && !draggingSprint) scale.onTouchEvent(event);
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                wheelRemainder = 0;
                resized = false;
                resizeEdges = 0;
                draggingSprint = false;
                moved = false;
                deletePressed = selected != null && deleteBounds(selected).contains(event.getX(), event.getY());
                if (deletePressed) return true;
                List<Keymap.Marker> markers = hitOrder();
                selected = null;
                for (Keymap.Marker marker : markers) {
                    JSONObject sprint = marker.kind == 5 ? marker.control.optJSONObject("sprint") : null;
                    if (sprint != null && sprint.optBoolean("enabled") && y(marker) > sprintHandleRadius()
                            && Math.hypot(event.getX() - x(marker), event.getY() - sprintY(marker, sprint))
                            <= Math.max(sprintHandleRadius(), EditorStyle.dp(getContext(), 16))) {
                        selected = marker;
                        draggingSprint = true;
                        listener.selected(marker);
                        invalidate();
                        return true;
                    }
                }
                for (Keymap.Marker marker : markers) {
                    RectF bounds = lookBounds(marker);
                    if (bounds == null) {
                        if (Math.hypot(event.getX() - x(marker), event.getY() - y(marker)) > radius(marker)) continue;
                        selected = marker;
                        break;
                    }
                    resizeEdges = edgesAt(bounds, event.getX(), event.getY());
                    if (resizeEdges != 0) {
                        selected = marker;
                        resizeStart.set(bounds);
                        resizeX = event.getX();
                        resizeY = event.getY();
                        break;
                    }
                    if (bounds.contains(event.getX(), event.getY())) {
                        selected = marker;
                        break;
                    }
                }
                if (selected != null) {
                    dragOffsetX = event.getX() - x(selected);
                    dragOffsetY = event.getY() - y(selected);
                }
                listener.selected(selected);
                invalidate();
                return true;
            case MotionEvent.ACTION_MOVE:
                if (draggingSprint && event.getPointerCount() == 1) {
                    double ring = sprintRing(selected);
                    if (ring > 0) {
                        double gap = (y(selected) - event.getY() - sprintHandleRadius() - ring) / ring;
                        Keymap.put(Keymap.child(selected.control, "sprint"), "gap",
                                Keymap.bound(gap, 0, maxSprintGap(selected)));
                        listener.changed();
                        invalidate();
                    }
                    return true;
                }
                if (resizeEdges != 0) {
                    if (event.getPointerCount() == 1) {
                        resizeLook(event.getX(), event.getY());
                        moved = true;
                    }
                    return true;
                }
                if (selected != null && !deletePressed && event.getPointerCount() == 1 && !resized && !scale.isInProgress()) {
                    float targetX = event.getX() - dragOffsetX;
                    float targetY = event.getY() - dragOffsetY;
                    if (!moved && Math.hypot(targetX - x(selected), targetY - y(selected))
                            < ViewConfiguration.get(getContext()).getScaledTouchSlop()) return true;
                    moved = true;
                    if (Keymap.wheelZone(selected.control)) {
                        RectF bounds = Keymap.wheelBounds(selected.control);
                        Keymap.moveWheelZone(document, selected.control, Keymap.wheelBounds(targetX / getWidth(),
                                targetY / getHeight(), bounds.width(), bounds.height()));
                    } else {
                        Keymap.move(selected.point, targetX / getWidth(), targetY / getHeight());
                    }
                    listener.changed();
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                if (draggingSprint) {
                    draggingSprint = false;
                    lastTap = null;
                    listener.selected(selected);
                    return true;
                }
                if (resizeEdges != 0) {
                    resizeEdges = 0;
                    lastTap = null;
                    listener.selected(selected);
                    return true;
                }
                if (event.getActionMasked() == MotionEvent.ACTION_CANCEL) return true;
                if (deletePressed) {
                    deletePressed = false;
                    if (selected != null && deleteBounds(selected).contains(event.getX(), event.getY())) listener.delete(selected);
                    lastTap = null;
                    return true;
                }
                if (!resized && !moved && selected != null) {
                    if (lastTap == selected.point && event.getEventTime() - lastTapTime <= ViewConfiguration.getDoubleTapTimeout()) {
                        lastTap = null;
                        listener.bind();
                    } else {
                        lastTap = selected.point;
                        lastTapTime = event.getEventTime();
                    }
                } else {
                    lastTap = null;
                }
                performClick();
                return true;
            default:
                return true;
        }
    }

    @Override public boolean performClick() {
        super.performClick();
        return true;
    }
}
