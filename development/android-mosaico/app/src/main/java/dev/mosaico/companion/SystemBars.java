package dev.mosaico.companion;

import android.app.Activity;
import android.os.Build;
import android.view.View;
import android.view.WindowInsets;

final class SystemBars {
    private SystemBars() {}

    static void setContent(Activity activity, View root) {
        if (Build.VERSION.SDK_INT >= 30) {
            activity.getWindow().setDecorFitsSystemWindows(false);
            int left = root.getPaddingLeft();
            int top = root.getPaddingTop();
            int right = root.getPaddingRight();
            int bottom = root.getPaddingBottom();
            root.setOnApplyWindowInsetsListener((view, insets) -> {
                var bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                view.setPadding(left + bars.left, top + bars.top, right + bars.right, bottom + bars.bottom);
                return insets;
            });
        }
        activity.setContentView(root);
        root.requestApplyInsets();
    }
}
