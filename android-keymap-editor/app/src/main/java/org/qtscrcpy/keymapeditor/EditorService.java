package org.qtscrcpy.keymapeditor;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.Context;
import android.content.res.Configuration;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.provider.Settings;
import android.view.Display;
import android.view.WindowManager;
import android.widget.Toast;
import org.json.JSONObject;

public final class EditorService extends Service {
    private static final String CHANNEL = "usb-editor";
    private final Handler handler = new Handler(Looper.getMainLooper());
    private UsbSession session;
    private EditorOverlay editor;
    private int generation;

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || "stop".equals(intent.getAction()) || !Settings.canDrawOverlays(this)) {
            stopSelf();
            return START_NOT_STICKY;
        }
        stopSession();
        Context language = EditorLanguage.localize(this);
        NotificationManager notifications = getSystemService(NotificationManager.class);
        notifications.createNotificationChannel(new NotificationChannel(CHANNEL,
                language.getString(R.string.app_name), NotificationManager.IMPORTANCE_LOW));
        PendingIntent stop = PendingIntent.getService(this, 0, new Intent(this, EditorService.class)
                .setAction("stop"), PendingIntent.FLAG_IMMUTABLE);
        Notification notification = new Notification.Builder(this, CHANNEL)
                .setContentTitle(language.getString(R.string.app_name))
                .setContentText(language.getString(R.string.session_ready))
                .setSmallIcon(android.R.drawable.ic_menu_edit)
                .addAction(new Notification.Action.Builder(null, language.getString(R.string.stop), stop).build())
                .setOngoing(true)
                .build();
        startForeground(1, notification);
        int current = ++generation;
        session = new UsbSession(intent.getIntExtra("port", 0), intent.getStringExtra("token"), handler,
                new UsbSession.Listener() {
                    @Override public void packet(JSONObject packet) {
                        if (current != generation) return;
                        switch (packet.optString("op")) {
                            case "list":
                                if (editor == null) {
                                    try {
                                        editor = new EditorOverlay(EditorLanguage.overlay(overlayContext()), session::send);
                                        JSONObject ready = new JSONObject();
                                        Keymap.put(ready, "op", "ready");
                                        session.send(ready);
                                    } catch (RuntimeException error) {
                                        stopSelf();
                                        return;
                                    }
                                }
                                editor.list(packet);
                                break;
                            case "saved":
                                if (editor != null) editor.saved(packet);
                                break;
                            case "bindingKey":
                                if (editor != null) editor.bindKey(packet.optString("key"));
                                break;
                            case "drawPointer":
                                if (editor != null) editor.drawPointer(packet.optBoolean("visible"),
                                        packet.optDouble("x", .5), packet.optDouble("y", .5));
                                break;
                            case "editorPointer":
                                if (editor != null) editor.setEditorGamePointer(packet.optBoolean("game"));
                                break;
                            case "typing":
                                if (editor != null) editor.setTypingToggle(packet.optBoolean("available"), packet.optBoolean("enabled"));
                                break;
                            case "pointer":
                                if (editor != null) editor.setPointerVisible(packet.optBoolean("visible", true), packet.optInt("change"));
                                break;
                            default:
                                break;
                        }
                    }
                    @Override public void disconnected() {
                        if (current != generation) return;
                        Toast.makeText(EditorService.this, language.getString(R.string.disconnected), Toast.LENGTH_SHORT).show();
                        stopSelf();
                    }
                });
        handler.postDelayed(() -> {
            if (current == generation && editor == null) stopSelf();
        }, 5000);
        return START_NOT_STICKY;
    }

    @Override public void onConfigurationChanged(Configuration config) {
        super.onConfigurationChanged(config);
        if (editor != null) editor.configurationChanged();
    }

    private Context overlayContext() {
        if (Build.VERSION.SDK_INT >= 30) {
            Display display = getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY);
            if (display != null) {
                return createDisplayContext(display).createWindowContext(
                        WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY, null);
            }
        }
        return this;
    }

    private void stopSession() {
        ++generation;
        if (session != null) {
            session.close();
            session = null;
        }
        if (editor != null) {
            editor.close();
            editor = null;
        }
    }

    @Override public void onDestroy() {
        stopSession();
        super.onDestroy();
    }

    @Override public IBinder onBind(Intent intent) { return null; }
}
