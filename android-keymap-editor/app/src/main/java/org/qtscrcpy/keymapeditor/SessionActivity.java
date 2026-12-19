package org.qtscrcpy.keymapeditor;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.provider.Settings;

public final class SessionActivity extends Activity {
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        String token = getIntent().getStringExtra("token");
        int port = getIntent().getIntExtra("port", 0);
        if (token != null && token.matches("[0-9a-f]{32}") && port >= 1024 && port <= 65535) {
            if (Settings.canDrawOverlays(this)) {
                startForegroundService(new Intent(this, EditorService.class)
                        .putExtra("token", token).putExtra("port", port));
            } else {
                startActivity(new Intent(this, MainActivity.class)
                        .putExtra("token", token).putExtra("port", port));
            }
        }
        finish();
        overridePendingTransition(0, 0);
    }
}
