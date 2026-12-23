package net.nemesispact.nativegame;

import android.app.AlertDialog;
import android.app.NativeActivity;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.view.DisplayCutout;
import android.view.InputDevice;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.window.OnBackInvokedDispatcher;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicLong;

public final class PactActivity extends NativeActivity {
    private static final String EYE_PERMISSION = "android.permission.EYE_TRACKING_FINE";
    private static final int EYE_REQUEST = 71;
    private volatile int eyeResult;
    private volatile long safeArea;
    private final AtomicBoolean backPending = new AtomicBoolean();
    private final AtomicLong uiRequest = new AtomicLong();
    private PactAccessibilityView accessibility;
    private volatile PactAudioFocus gameAudio;

    // Read from the native game thread, without touching View state from it.
    public long safeInsets() { return safeArea; }
    public long takeUiRequest() {
        if (backPending.getAndSet(false)) {
            uiRequest.set(0);
            return -2;
        }
        return uiRequest.getAndSet(0);
    }
    public boolean hasPad(int id) { return InputDevice.getDevice(id) != null; }
    public int takeAudioState() { return gameAudio.takeState(); }
    public void setGameAudioEnabled(boolean enabled) {
        runOnUiThread(() -> gameAudio.setEnabled(enabled));
    }
    public void requestGameAudio() {
        runOnUiThread(() -> gameAudio.retryAfterInput());
    }

    // Neither side waits for the other thread. The game owns all hit testing.
    public void publishButtonStates(int revision, boolean structure, int[] bounds, byte[] names) {
        runOnUiThread(() -> {
            if (accessibility != null) accessibility.publish(revision, structure, bounds, names);
        });
    }

    public void hoverButton(int id) {
        runOnUiThread(() -> {
            if (accessibility != null) accessibility.hover(id);
        });
    }

    private static long packInsets(int left, int top, int right, int bottom) {
        return (left & 0xffffL) | ((top & 0xffffL) << 16) |
            ((right & 0xffffL) << 32) | ((bottom & 0xffffL) << 48);
    }

    @SuppressWarnings("deprecation")
    private static long readSafeArea(WindowInsets insets) {
        if (Build.VERSION.SDK_INT >= 30) {
            android.graphics.Insets edges = insets.getInsets(WindowInsets.Type.displayCutout()
                | WindowInsets.Type.systemBars() | WindowInsets.Type.mandatorySystemGestures());
            return packInsets(edges.left, edges.top, edges.right, edges.bottom);
        }
        int left = insets.getSystemWindowInsetLeft(), top = insets.getSystemWindowInsetTop();
        int right = insets.getSystemWindowInsetRight(), bottom = insets.getSystemWindowInsetBottom();
        if (Build.VERSION.SDK_INT >= 28) {
            DisplayCutout cutout = insets.getDisplayCutout();
            if (cutout != null) {
                left = Math.max(left, cutout.getSafeInsetLeft());
                top = Math.max(top, cutout.getSafeInsetTop());
                right = Math.max(right, cutout.getSafeInsetRight());
                bottom = Math.max(bottom, cutout.getSafeInsetBottom());
            }
        }
        if (Build.VERSION.SDK_INT >= 29) {
            android.graphics.Insets edges = insets.getMandatorySystemGestureInsets();
            left = Math.max(left, edges.left);
            top = Math.max(top, edges.top);
            right = Math.max(right, edges.right);
            bottom = Math.max(bottom, edges.bottom);
        }
        return packInsets(left, top, right, bottom);
    }

    public boolean hasEyePermission() {
        return checkSelfPermission(EYE_PERMISSION) == PackageManager.PERMISSION_GRANTED;
    }

    // The native game calls this only after the player selects Eye selection.
    public void askEyePermission() {
        eyeResult = 0;
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) { eyeResult = -1; return; }
            if (hasEyePermission()) eyeResult = 1;
            else requestPermissions(new String[]{EYE_PERMISSION}, EYE_REQUEST);
        });
    }

    public int eyePermissionResult() { return eyeResult; }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == EYE_REQUEST) eyeResult = hasEyePermission() ? 1 : -1;
    }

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

    @SuppressWarnings("deprecation")
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        setVolumeControlStream(android.media.AudioManager.STREAM_MUSIC);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (BuildConfig.IS_XR) return;
        gameAudio = new PactAudioFocus(this, () -> {
            backPending.set(false);
            uiRequest.set(0);
        });
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> backPending.set(true));
        }
        // On Android 15+ this is already enforced for the phone target.
        if (Build.VERSION.SDK_INT >= 30 && Build.VERSION.SDK_INT < 35) {
            getWindow().setDecorFitsSystemWindows(false);
        }
        View content = findViewById(android.R.id.content);
        accessibility = new PactAccessibilityView(this, uiRequest);
        addContentView(accessibility, new ViewGroup.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        content.setOnApplyWindowInsetsListener((view, insets) -> {
            safeArea = readSafeArea(insets);
            return view.onApplyWindowInsets(insets);
        });
        content.requestApplyInsets();
    }

    @Override protected void onResume() {
        super.onResume();
        if (gameAudio != null) gameAudio.resume();
    }

    @Override protected void onPause() {
        if (gameAudio != null) gameAudio.pause();
        backPending.set(false);
        uiRequest.set(0);
        super.onPause();
    }

    @SuppressWarnings("deprecation")
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused && !BuildConfig.IS_XR) {
            if (Build.VERSION.SDK_INT >= 30) {
                WindowInsetsController controller = getWindow().getInsetsController();
                if (controller != null) {
                    controller.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                    controller.hide(WindowInsets.Type.systemBars());
                }
                return;
            }
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
    }
}
