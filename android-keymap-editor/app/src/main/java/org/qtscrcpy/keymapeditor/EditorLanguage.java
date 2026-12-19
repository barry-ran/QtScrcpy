package org.qtscrcpy.keymapeditor;

import android.content.Context;
import android.content.res.Configuration;
import android.os.LocaleList;
import java.util.Locale;

final class EditorLanguage {
    static final String[] TAGS = {"", "en", "ar", "ja", "ko", "zh-CN"};
    private static final String PREFERENCES = "editor_preferences";

    static String selected(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE).getString("language", "");
    }

    static void select(Context context, String tag) {
        context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE).edit().putString("language", tag).apply();
    }

    static Context localize(Context context) {
        String tag = selected(context);
        if (tag.isEmpty()) return context;
        Configuration config = new Configuration(context.getResources().getConfiguration());
        config.setLocales(new LocaleList(Locale.forLanguageTag(tag)));
        return context.createConfigurationContext(config);
    }

    static Context overlay(Context window) {
        // Keep the window context for WindowManager while refreshing strings for each new panel.
        return new android.view.ContextThemeWrapper(window, R.style.KeymapTheme) {
            private String tag;
            private android.content.res.Resources resources;

            @Override public android.content.res.Resources getResources() {
                String latest = selected(window);
                if (!latest.equals(tag)) {
                    tag = latest;
                    resources = localize(window).getResources();
                }
                return resources;
            }
        };
    }
}
