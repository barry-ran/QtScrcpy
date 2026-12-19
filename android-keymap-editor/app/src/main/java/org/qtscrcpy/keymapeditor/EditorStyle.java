package org.qtscrcpy.keymapeditor;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.GradientDrawable;
import android.graphics.Color;
import android.graphics.drawable.RippleDrawable;
import android.widget.Button;
import android.widget.LinearLayout;
import android.view.View;

final class EditorStyle {
    static int dp(Context context, float value) {
        return Math.round(value * context.getResources().getDisplayMetrics().density);
    }

    static GradientDrawable surface(Context context, int color, float radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(context.getColor(color));
        shape.setCornerRadius(dp(context, radius));
        return shape;
    }

    static void button(Button button, boolean primary) {
        Context context = button.getContext();
        button.setAllCaps(false);
        button.setMinWidth(0);
        button.setMinimumWidth(0);
        button.setTextColor(primary ? 0xfff5fff6 : context.getColor(R.color.text));
        control(button, primary);
        int horizontal = dp(context, 9);
        button.setPadding(horizontal, 0, horizontal, 0);
        button.setElevation(dp(context, 2));
    }

    static void control(View view, boolean primary) {
        Context context = view.getContext();
        view.setBackground(new RippleDrawable(ColorStateList.valueOf(0x284b8d63),
                primary ? solidAccent(context) : surface(context, R.color.control_surface, 10), null));
    }

    static void space(LinearLayout layout, int gap) {
        GradientDrawable divider = new GradientDrawable();
        divider.setColor(Color.TRANSPARENT);
        layout.setClipChildren(false);
        layout.setClipToPadding(false);
        if (layout.getOrientation() == LinearLayout.VERTICAL) {
            divider.setSize(1, dp(layout.getContext(), gap));
        } else {
            divider.setSize(dp(layout.getContext(), gap), 1);
        }
        layout.setDividerDrawable(divider);
        layout.setShowDividers(LinearLayout.SHOW_DIVIDER_MIDDLE);
    }

    private static GradientDrawable solidAccent(Context context) {
        GradientDrawable shape = surface(context, R.color.accent, 10);
        shape.setColor(0xff36684d);
        return shape;
    }
}
