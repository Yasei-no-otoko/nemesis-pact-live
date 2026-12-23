package net.nemesispact.nativegame;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Rect;
import android.os.Bundle;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.widget.Button;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicLong;

/** Virtual controls for the flat Vulkan surface. Never intercept ordinary touches or key events. */
@SuppressLint("ViewConstructor") // Created only by PactActivity with its per-instance input mailbox.
@SuppressWarnings("deprecation") // Node.obtain and parent bounds are required on the older supported APIs.
final class PactAccessibilityView extends View implements AccessibilityManager.AccessibilityStateChangeListener {
    private static final int NONE = 0;
    private static final long SNAPSHOT = -1;
    private final AccessibilityManager manager;
    private final AtomicLong request;
    private final ArrayList<Control> controls = new ArrayList<>();
    private final int[] location = new int[2];
    private int revision, focused, hovered;

    private static final class Control {
        final int id;
        final Rect bounds;
        final String label;
        final boolean selected;
        Control(int id, Rect bounds, String label, boolean selected) {
            this.id = id;
            this.bounds = bounds;
            this.label = label;
            this.selected = selected;
        }
    }

    PactAccessibilityView(Context context, AtomicLong request) {
        super(context);
        this.request = request;
        manager = context.getSystemService(AccessibilityManager.class);
        setWillNotDraw(true);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        manager.addAccessibilityStateChangeListener(this);
        refresh();
    }

    @Override protected void onDetachedFromWindow() {
        manager.removeAccessibilityStateChangeListener(this);
        removeCallbacks(poll);
        request.set(0);
        super.onDetachedFromWindow();
    }

    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        refresh();
    }

    @Override public void onAccessibilityStateChanged(boolean enabled) { refresh(); }

    private boolean active() { return isAttachedToWindow() && hasWindowFocus() && manager.isEnabled(); }
    private final Runnable poll = this::refresh;

    private void refresh() {
        removeCallbacks(poll);
        if (active()) {
            // No timer, game traversal or JNI payload when no service is listening.
            request.compareAndSet(0, SNAPSHOT);
            postDelayed(poll, 180);
        } else {
            request.set(0);
            hovered = focused = NONE;
        }
    }

    private Control find(int id) {
        for (Control c : controls) if (id == c.id) return c;
        return null;
    }

    // Called exclusively on the UI thread. Each entry is id, l, t, r, b, UTF-8 byte count, selected.
    void publish(int revision, boolean structure, int[] entries, byte[] names) {
        Control oldFocus = find(focused);
        controls.clear();
        this.revision = revision;
        for (int i = 0, offset = 0; i + 6 < entries.length; i += 7) {
            int length = entries[i + 5];
            Rect bounds = new Rect(entries[i + 1], entries[i + 2], entries[i + 3], entries[i + 4]);
            String text = new String(names, offset, length, StandardCharsets.UTF_8);
            controls.add(new Control(entries[i], bounds, text, entries[i + 6] != 0));
            offset += length;
        }
        if (find(hovered) == null) hovered = NONE;
        Control newFocus = find(focused);
        if (oldFocus != null && newFocus == null) {
            focused = NONE;
            emit(oldFocus, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
        } else if (oldFocus != null && !oldFocus.selected && newFocus.selected) {
            emit(newFocus, AccessibilityEvent.TYPE_VIEW_SELECTED);
        }
        // Timer text may change several times per second. Preserve focus and
        // avoid repeatedly announcing the entire HUD for a ticking cooldown.
        if (structure && active()) {
            AccessibilityEvent event = AccessibilityEvent.obtain(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
            event.setContentChangeTypes(AccessibilityEvent.CONTENT_CHANGE_TYPE_SUBTREE);
            sendAccessibilityEventUnchecked(event);
        }
    }

    private void emit(Control c, int type) {
        ViewParent parent = getParent();
        if (c == null || parent == null || !active()) return;
        AccessibilityEvent event = AccessibilityEvent.obtain(type);
        event.setSource(this, c.id);
        event.setPackageName(getContext().getPackageName());
        event.setClassName(Button.class.getName());
        event.setEnabled(true);
        event.getText().add(c.label);
        parent.requestSendAccessibilityEvent(this, event);
    }

    void hover(int id) {
        if (!active() || !manager.isTouchExplorationEnabled() || hovered == id) return;
        Control previous = find(hovered), next = find(id);
        hovered = next == null ? NONE : id;
        emit(next, AccessibilityEvent.TYPE_VIEW_HOVER_ENTER);
        emit(previous, AccessibilityEvent.TYPE_VIEW_HOVER_EXIT);
    }

    @Override public boolean dispatchHoverEvent(MotionEvent event) {
        if (!active() || !manager.isTouchExplorationEnabled()) return super.dispatchHoverEvent(event);
        getLocationInWindow(location);
        int x = (int) event.getX() + location[0], y = (int) event.getY() + location[1];
        if (event.getActionMasked() != MotionEvent.ACTION_HOVER_EXIT) {
            for (Control c : controls) {
                if (c.bounds.contains(x, y)) {
                    hover(c.id);
                    return true;
                }
            }
        }
        hover(NONE);
        return false;
    }

    private AccessibilityNodeInfo buttonNode(Control c) {
        AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(this, c.id);
        info.setParent(this);
        info.setClassName(Button.class.getName());
        info.setPackageName(getContext().getPackageName());
        info.setText(c.label);
        info.setEnabled(true);
        info.setFocusable(true);
        info.setClickable(true);
        info.setSelected(c.selected);
        info.setVisibleToUser(isShown());
        info.setAccessibilityFocused(c.id == focused);
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
        info.addAction(c.id == focused ? AccessibilityNodeInfo.AccessibilityAction.ACTION_CLEAR_ACCESSIBILITY_FOCUS
                                       : AccessibilityNodeInfo.AccessibilityAction.ACTION_ACCESSIBILITY_FOCUS);
        Rect bounds = new Rect(c.bounds);
        getLocationInWindow(location);
        bounds.offset(-location[0], -location[1]);
        info.setBoundsInParent(bounds);
        getLocationOnScreen(location);
        bounds.offset(location[0], location[1]);
        info.setBoundsInScreen(bounds);
        return info;
    }

    @Override public AccessibilityNodeProvider getAccessibilityNodeProvider() { return provider; }

    private final AccessibilityNodeProvider provider = new AccessibilityNodeProvider() {
        @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
            if (id == HOST_VIEW_ID) {
                AccessibilityNodeInfo host = AccessibilityNodeInfo.obtain(PactAccessibilityView.this);
                onInitializeAccessibilityNodeInfo(host);
                host.setClassName("android.view.ViewGroup");
                for (Control control : controls) host.addChild(PactAccessibilityView.this, control.id);
                if (controls.isEmpty() && active()) request.compareAndSet(0, SNAPSHOT);
                return host;
            }
            Control c = find(id);
            return c == null ? null : buttonNode(c);
        }

        @Override public List<AccessibilityNodeInfo> findAccessibilityNodeInfosByText(String text, int id) {
            List<AccessibilityNodeInfo> matches = new ArrayList<>();
            String needle = text.toLowerCase(Locale.ROOT);
            for (Control c : controls) {
                if ((id == HOST_VIEW_ID || id == c.id) && c.label.toLowerCase(Locale.ROOT).contains(needle))
                    matches.add(buttonNode(c));
            }
            return matches;
        }

        @Override public AccessibilityNodeInfo findFocus(int focus) {
            return focus == AccessibilityNodeInfo.FOCUS_ACCESSIBILITY && focused != NONE
                ? createAccessibilityNodeInfo(focused) : null;
        }

        @Override public boolean performAction(int id, int action, Bundle args) {
            if (id == HOST_VIEW_ID) return performAccessibilityAction(action, args);
            Control c = find(id);
            if (c == null || !active()) return false;
            if (action == AccessibilityNodeInfo.ACTION_CLICK) {
                long command = ((long) revision << 32) | (id & 0xffffffffL);
                if (!request.compareAndSet(SNAPSHOT, command) && !request.compareAndSet(0, command))
                    return false;
                emit(c, AccessibilityEvent.TYPE_VIEW_CLICKED);
                return true;
            }
            if (action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS && focused != id) {
                emit(find(focused), AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
                focused = id;
                emit(c, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED);
                return true;
            }
            if (action == AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS && focused == id) {
                focused = NONE;
                emit(c, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
                return true;
            }
            return false;
        }
    };
}
