package org.qtscrcpy.keymapeditor;

import java.util.ArrayList;
import android.graphics.RectF;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class Keymap {
    static final String[] TYPES = {"KMT_CLICK", "FIRE", "KMT_CLICK_TWICE", "KMT_CLICK_MULTI",
            "KMT_DRAG", "KMT_STEER_WHEEL", "KMT_MOUSE_MOVE", "KMT_ANDROID_KEY", "WHEEL_SCROLL", "WHEEL_ZOOM"};
    static final int[] LABELS = {R.string.tap, R.string.fire, R.string.double_tap, R.string.multi_tap,
            R.string.swipe, R.string.joystick, R.string.look, R.string.android_key, R.string.wheel_scroll, R.string.wheel_zoom};
    static final String[] ICONS = {"◎", "◉", "⊚", "⋯", "↕", "✚", "⊕", "⌨", "☝↕", "🤏"};
    static boolean wheelZone(JSONObject node) {
        String type = node.optString("type");
        return type.equals("WHEEL_SCROLL") || type.equals("WHEEL_ZOOM");
    }

    static RectF wheelBounds(double x, double y, double width, double height) {
        float left = (float) bound(x - width / 2, 0, 1 - width);
        float top = (float) bound(y - height / 2, 0, 1 - height);
        return new RectF(left, top, (float) (left + width), (float) (top + height));
    }

    static RectF wheelBounds(JSONObject zone) {
        JSONObject pos = zone.optJSONObject("pos"), area = zone.optJSONObject("touchArea");
        return wheelBounds(pos.optDouble("x", .5), pos.optDouble("y", .5),
                bound(area == null ? .24 : area.optDouble("width", .24), .02, 1),
                bound(area == null ? .24 : area.optDouble("height", .24), .02, 1));
    }

    private static List<RectF> wheelObstacles(JSONObject root, JSONObject zone) {
        List<RectF> obstacles = new ArrayList<>();
        JSONArray nodes = nodes(root);
        for (int i = 0; i < nodes.length(); i++) {
            JSONObject other = nodes.optJSONObject(i);
            if (other != null && wheelZone(other) && !other.optString("type").equals(zone.optString("type"))) {
                obstacles.add(wheelBounds(other));
            }
        }
        return obstacles;
    }

    private static boolean overlaps(RectF first, RectF second) {
        return Math.min(first.right, second.right) - Math.max(first.left, second.left) > 1e-6
                && Math.min(first.bottom, second.bottom) - Math.max(first.top, second.top) > 1e-6;
    }

    private static boolean placeWheelZone(JSONObject root, JSONObject zone) {
        RectF wanted = wheelBounds(zone);
        List<RectF> obstacles = wheelObstacles(root, zone);
        List<Float> xs = new ArrayList<>(), ys = new ArrayList<>();
        java.util.Collections.addAll(xs, wanted.left, 0f, 1 - wanted.width());
        java.util.Collections.addAll(ys, wanted.top, 0f, 1 - wanted.height());
        for (RectF obstacle : obstacles) {
            java.util.Collections.addAll(xs, obstacle.left - wanted.width(), obstacle.right);
            java.util.Collections.addAll(ys, obstacle.top - wanted.height(), obstacle.bottom);
        }
        RectF best = null;
        double distance = Double.POSITIVE_INFINITY;
        for (float x : xs) for (float y : ys) {
            if (x < -1e-6 || y < -1e-6 || x + wanted.width() > 1 + 1e-6 || y + wanted.height() > 1 + 1e-6) continue;
            RectF candidate = new RectF(x, y, x + wanted.width(), y + wanted.height());
            double gap = Math.hypot(x - wanted.left, y - wanted.top);
            if (gap < distance && obstacles.stream().noneMatch(other -> overlaps(candidate, other))) {
                best = candidate;
                distance = gap;
            }
        }
        if (best == null) return false;
        move(child(zone, "pos"), best.centerX(), best.centerY());
        return true;
    }

    static void moveWheelZone(JSONObject root, JSONObject zone, RectF target) {
        RectF current = wheelBounds(zone);
        double contact = 1;
        for (RectF other : wheelObstacles(root, zone)) {
            double[] start = {current.right - other.left, other.right - current.left,
                    current.bottom - other.top, other.bottom - current.top};
            double[] end = {target.right - other.left, other.right - target.left,
                    target.bottom - other.top, other.bottom - target.top};
            double enter = 0, leave = 1;
            for (int edge = 0; edge < 4; edge++) {
                double change = end[edge] - start[edge];
                if (change > 0) enter = Math.max(enter, -start[edge] / change);
                else if (change < 0) leave = Math.min(leave, -start[edge] / change);
                else if (start[edge] <= 0) { leave = 0; break; }
            }
            if (enter < leave) contact = Math.min(contact, enter);
        }
        if (contact < 1) contact = Math.max(0, contact - 1e-6);
        move(child(zone, "pos"), current.centerX() + (target.centerX() - current.centerX()) * contact,
                current.centerY() + (target.centerY() - current.centerY()) * contact);
        moveArea(child(zone, "touchArea"), current.width() + (target.width() - current.width()) * contact,
                current.height() + (target.height() - current.height()) * contact);
    }
    static final String[] DIRECTION_KEYS = {"leftKey", "rightKey", "upKey", "downKey"};
    static final String[] DIRECTION_OFFSETS = {"leftOffset", "rightOffset", "upOffset", "downOffset"};

    static void put(JSONObject node, String key, Object value) {
        try {
            node.put(key, value);
        } catch (JSONException error) {
            throw new IllegalArgumentException(error);
        }
    }

    static void put(JSONArray nodes, int index, Object value) {
        try {
            nodes.put(index, value);
        } catch (JSONException error) {
            throw new IllegalArgumentException(error);
        }
    }

    static JSONObject fresh() {
        JSONObject root = new JSONObject();
        put(root, "switchKey", "Key_Control");
        put(root, "physicalKeys", true);
        put(root, "keyMapNodes", new JSONArray());
        return root;
    }

    static JSONObject child(JSONObject node, String key) {
        JSONObject result = node.optJSONObject(key);
        if (result == null) {
            result = new JSONObject();
            put(node, key, result);
        }
        return result;
    }

    static JSONArray nodes(JSONObject root) {
        JSONArray array = root.optJSONArray("keyMapNodes");
        if (array == null) {
            array = new JSONArray();
            put(root, "keyMapNodes", array);
        }
        return array;
    }

    static int kind(JSONObject node) {
        if (node.optBoolean("fire")) return 1;
        String type = node.optString("type");
        for (int i = 0; i < TYPES.length; i++) {
            if (TYPES[i].equals(type)) return i;
        }
        return 0;
    }

    static double bound(double value, double lower, double upper) {
        return Math.max(lower, Math.min(upper, value));
    }

    static void move(JSONObject position, double x, double y) {
        put(position, "x", bound(x, 0, 1));
        put(position, "y", bound(y, 0, 1));
    }

    static JSONObject add(JSONObject root, String type, double x, double y) {
        JSONObject node = new JSONObject();
        if (type.equals("KMT_MOUSE_MOVE")) {
            node = root.optJSONObject("mouseMoveMap");
            if (node == null) {
                node = new JSONObject();
                put(root, "mouseMoveMap", node);
                put(node, "speedRatioX", 1);
                put(node, "speedRatioY", 1);
                moveArea(child(node, "touchArea"), 0.16, 0.16);
            }
            move(child(node, "startPos"), x, y);
            return node;
        }
        JSONArray nodes = nodes(root);
        put(node, "type", type.equals("FIRE") ? "KMT_CLICK" : type);
        switch (type) {
            case "WHEEL_SCROLL":
            case "WHEEL_ZOOM":
                move(child(node, "pos"), x, y);
                moveArea(child(node, "touchArea"), .24, .24);
                if (!placeWheelZone(root, node)) return null;
                break;
            case "KMT_STEER_WHEEL":
                for (int i = 0; i < nodes.length(); i++) {
                    JSONObject prior = nodes.optJSONObject(i);
                    if (prior != null && type.equals(prior.optString("type"))) {
                        move(child(prior, "centerPos"), x, y);
                        return prior;
                    }
                }
                move(child(node, "centerPos"), x, y);
                put(child(node, "editorVisual"), "followRing", true);
                put(node, "randomTouch", true);
                String[] keys = {"Key_A", "Key_D", "Key_W", "Key_S"};
                for (int i = 0; i < keys.length; i++) {
                    put(node, DIRECTION_KEYS[i], keys[i]);
                    put(node, DIRECTION_OFFSETS[i], 0.1);
                }
                break;
            case "KMT_DRAG":
                move(child(node, "startPos"), x, y);
                move(child(node, "endPos"), x, y > .25 ? y - .2 : y + .2);
                put(node, "startDelay", 0);
                put(node, "dragSpeed", 1);
                break;
            case "KMT_CLICK_MULTI":
                JSONObject step = new JSONObject();
                put(step, "delay", 100);
                move(child(step, "pos"), x, y);
                put(node, "clickNodes", new JSONArray().put(step));
                put(node, "randomTouch", true);
                break;
            case "KMT_ANDROID_KEY":
                move(child(child(node, "editorVisual"), "position"), x, y);
                put(node, "androidKey", 4);
                break;
            default:
                move(child(node, "pos"), x, y);
                put(node, "randomTouch", true);
                if (!type.equals("KMT_CLICK_TWICE")) put(node, "switchMap", false);
                if (type.equals("FIRE")) {
                    put(node, "fire", true);
                    put(node, "fireMotion", true);
                }
                break;
        }
        nodes.put(node);
        return node;
    }

    static void moveArea(JSONObject area, double w, double h) {
        put(area, "width", bound(w, .02, 1));
        put(area, "height", bound(h, .02, 1));
    }

    static final class Marker {
        final JSONObject control;
        final JSONObject visual;
        final JSONObject point;
        final int kind;
        final String label;

        Marker(JSONObject control, JSONObject visual, JSONObject point, int kind, String label) {
            this.control = control;
            this.visual = visual;
            this.point = point;
            this.kind = kind;
            this.label = label.startsWith("Key_") ? label.substring(4) : label;
        }

        double scale() {
            JSONObject style = visual.optJSONObject("editorVisual");
            return style == null ? 1 : bound(style.optDouble("scale", 1), .5, 2);
        }
    }

    static List<Marker> markers(JSONObject root) {
        List<Marker> markers = new ArrayList<>();
        JSONObject mouse = root.optJSONObject("mouseMoveMap");
        if (mouse != null) {
            marker(markers, mouse, mouse, "startPos", 6, "");
            JSONObject eyes = mouse.optJSONObject("smallEyes");
            if (eyes != null) marker(markers, mouse, eyes, "pos", 8, eyes.optString("key"));
        }
        JSONArray nodes = root.optJSONArray("keyMapNodes");
        if (nodes == null) return markers;
        for (int i = 0; i < nodes.length(); i++) {
            JSONObject node = nodes.optJSONObject(i);
            if (node == null) continue;
            String label = node.optString("key");
            int kind = kind(node);
            switch (kind) {
                case 8:
                case 9:
                    marker(markers, node, node, "pos", kind + 1, "");
                    break;
                case 3:
                    JSONArray steps = node.optJSONArray("clickNodes");
                    if (steps == null) break;
                    for (int j = 0; j < steps.length(); j++) {
                        JSONObject step = steps.optJSONObject(j);
                        if (step != null) marker(markers, node, step, "pos", kind,
                                (j == 0 ? label + " " : "") + (j + 1));
                    }
                    break;
                case 4:
                    marker(markers, node, node, "startPos", kind, label);
                    marker(markers, node, node, "endPos", kind, "↥");
                    break;
                case 5:
                    marker(markers, node, node, "centerPos", kind, "");
                    break;
                case 7:
                    JSONObject visual = node.optJSONObject("editorVisual");
                    if (visual != null) marker(markers, node, visual, "position", kind, label);
                    break;
                default:
                    marker(markers, node, node, "pos", kind, label);
                    break;
            }
        }
        return markers;
    }

    private static void marker(List<Marker> markers, JSONObject control, JSONObject source,
                               String key, int kind, String label) {
        JSONObject position = source.optJSONObject(key);
        if (position != null) {
            JSONObject style = kind == 8 ? source : control;
            markers.add(new Marker(control, style, position, kind, label));
        }
    }
}
