package org.qtscrcpy.keymapeditor;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.FrameLayout;
import android.view.Gravity;
import android.graphics.Typeface;

public final class MainActivity extends Activity {
    @Override protected void attachBaseContext(android.content.Context base) {
        super.attachBaseContext(EditorLanguage.localize(base));
    }
    private Button permission;
    private TextView permissionStatus;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        showInstructions();
    }

    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        showInstructions();
        if (Settings.canDrawOverlays(this)) connectIfRequested();
    }

    @Override protected void onResume() {
        super.onResume();
        updatePermissionState();
        if (Settings.canDrawOverlays(this)) {
            connectIfRequested();
        }
    }

    private void showInstructions() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        int padding = EditorStyle.dp(this, 24);
        panel.setPadding(padding, padding, padding, padding);
        panel.setBackground(EditorStyle.surface(this, R.color.card, 22));
        TextView title = new TextView(this);
        title.setText(R.string.app_name);
        title.setTextSize(28);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        title.setTextColor(getColor(R.color.text));
        panel.addView(title);
        TextView text = new TextView(this);
        text.setText(R.string.instructions);
        text.setTextSize(16);
        text.setTextColor(getColor(R.color.muted));
        text.setPadding(0, EditorStyle.dp(this, 12), 0, EditorStyle.dp(this, 20));
        panel.addView(text);
        permission = new Button(this);
        EditorStyle.button(permission, true);
        permission.setText(R.string.grant_overlay);
        permission.setOnClickListener(view -> {
            startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                    Uri.parse("package:" + getPackageName())));
        });
        panel.addView(permission, new LinearLayout.LayoutParams(-1, EditorStyle.dp(this, 48)));
        permissionStatus = new TextView(this);
        permissionStatus.setText(R.string.overlay_granted);
        permissionStatus.setTextColor(getColor(R.color.text));
        panel.addView(permissionStatus);
        android.widget.Spinner language = new android.widget.Spinner(this, android.widget.Spinner.MODE_DROPDOWN);
        String[] languages = {getString(R.string.language_auto), "English", "العربية", "日本語", "한국어", "简体中文"};
        int current = Math.max(0, java.util.Arrays.asList(EditorLanguage.TAGS).indexOf(EditorLanguage.selected(this)));
        var adapter = new android.widget.ArrayAdapter<>(this, android.R.layout.simple_spinner_item, languages);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        language.setAdapter(adapter);
        language.setSelection(current);
        language.setContentDescription(getString(R.string.language_title));
        var chevron = getDrawable(R.drawable.ic_chevron_down).mutate();
        chevron.setTint(getColor(R.color.text));
        var background = new android.graphics.drawable.LayerDrawable(new android.graphics.drawable.Drawable[]{
                EditorStyle.surface(this, R.color.control_surface, 12), chevron});
        int icon = EditorStyle.dp(this, 16);
        background.setLayerSize(1, icon, icon);
        background.setLayerGravity(1, Gravity.END | Gravity.CENTER_VERTICAL);
        background.setLayerInsetEnd(1, EditorStyle.dp(this, 10));
        language.setBackground(background);
        language.setPaddingRelative(EditorStyle.dp(this, 10), 0, EditorStyle.dp(this, 30), 0);
        language.setPopupBackgroundDrawable(EditorStyle.surface(this, R.color.card, 12));
        language.setOnItemSelectedListener(new android.widget.AdapterView.OnItemSelectedListener() {
            @Override public void onItemSelected(android.widget.AdapterView<?> parent, android.view.View view, int chosen, long id) {
                if (chosen != current) {
                    EditorLanguage.select(MainActivity.this, EditorLanguage.TAGS[chosen]);
                    recreate();
                }
            }
            @Override public void onNothingSelected(android.widget.AdapterView<?> parent) {}
        });
        FrameLayout root = new FrameLayout(this);
        root.setLayoutDirection(getResources().getConfiguration().getLayoutDirection());
        root.setBackgroundColor(getColor(R.color.surface));
        FrameLayout.LayoutParams position = new FrameLayout.LayoutParams(-1, -2, Gravity.CENTER);
        position.setMargins(padding, padding, padding, padding);
        root.addView(panel, position);
        FrameLayout.LayoutParams languagePosition = new FrameLayout.LayoutParams(
                EditorStyle.dp(this, 155), EditorStyle.dp(this, 40), Gravity.TOP | Gravity.END);
        languagePosition.setMargins(padding, EditorStyle.dp(this, 12), padding, 0);
        root.addView(language, languagePosition);
        setContentView(root);
        updatePermissionState();
    }

    private void updatePermissionState() {
        boolean granted = Settings.canDrawOverlays(this);
        permission.setVisibility(granted ? android.view.View.GONE : android.view.View.VISIBLE);
        permissionStatus.setVisibility(granted ? android.view.View.VISIBLE : android.view.View.GONE);
    }

    private void connectIfRequested() {
        String token = getIntent().getStringExtra("token");
        int port = getIntent().getIntExtra("port", 0);
        if (token == null || !token.matches("[0-9a-f]{32}") || port < 1024 || port > 65535) {
            return;
        }
        Intent session = new Intent(this, EditorService.class);
        session.putExtra("token", token);
        session.putExtra("port", port);
        getIntent().removeExtra("token");
        startForegroundService(session);
        finish();
    }
}
