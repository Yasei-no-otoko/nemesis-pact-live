package android.content;

import android.media.AudioManager;

/** Test facade with one foreground receiver and one injectable audio service. */
public final class Context {
    public static final int RECEIVER_NOT_EXPORTED = 4;
    public final AudioManager sound;
    public int registrations, removals, flags;
    private BroadcastReceiver receiver;

    public Context(AudioManager sound) { this.sound = sound; }

    public <T> T getSystemService(Class<T> type) {
        if (type != AudioManager.class) throw new AssertionError("Unexpected service lookup");
        return type.cast(sound);
    }

    public Intent registerReceiver(BroadcastReceiver next, IntentFilter filter) {
        return registerReceiver(next, filter, 0);
    }

    public Intent registerReceiver(BroadcastReceiver next, IntentFilter filter, int flags) {
        if (receiver != null || next == null || !AudioManager.ACTION_AUDIO_BECOMING_NOISY.equals(filter.action))
            throw new AssertionError("Duplicate or invalid receiver registration");
        receiver = next;
        this.flags = flags;
        registrations++;
        return null;
    }

    public void unregisterReceiver(BroadcastReceiver old) {
        if (receiver != old || receiver == null) throw new AssertionError("Unbalanced receiver lifecycle");
        receiver = null;
        removals++;
    }

    public void unplug() {
        if (receiver != null) receiver.onReceive(this, new Intent(AudioManager.ACTION_AUDIO_BECOMING_NOISY));
    }
}
