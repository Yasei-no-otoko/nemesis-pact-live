package net.nemesispact.nativegame;

import android.app.AlertDialog;
import android.app.NativeActivity;
import android.os.Bundle;
import android.view.View;
import android.view.WindowManager;

public final class PactActivity extends NativeActivity {
    // Called by the NDK thread. Both APKs share the same compiled C++ game.
    public boolean usesOpenXR() { return BuildConfig.IS_XR; }

    public void showGraphicsFailure(String detail) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            new AlertDialog.Builder(this).setTitle(BuildConfig.IS_XR ? "OpenXR" : "Vulkan")
                .setMessage(detail).setPositiveButton(android.R.string.ok, (dialog, id) -> finish())
                .setOnCancelListener(dialog -> finish()).show();
        });
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused && !BuildConfig.IS_XR) {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
    }
}
