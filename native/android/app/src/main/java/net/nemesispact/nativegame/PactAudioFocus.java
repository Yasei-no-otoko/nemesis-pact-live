package net.nemesispact.nativegame;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;

import java.util.concurrent.atomic.AtomicInteger;

/** The main thread owns Android audio focus. The NDK looper only reads the mailbox. */
final class PactAudioFocus {
    // Keep in sync with syncPhoneAudio in main.cpp. A rapid loss/gain must still pause a flight.
    private static final int GRANTED = 1, INTERRUPTED = 2, WAIT_FOR_INPUT = 4;
    private final AtomicInteger mailbox = new AtomicInteger();
    private final Context context;
    private final AudioManager audio;
    private final Runnable cancelInput;
    private AudioFocusRequest request;
    private boolean resumed, enabled, waitForInput;
    private int generation;

    PactAudioFocus(Context context, Runnable cancelInput) {
        this.context = context;
        this.cancelInput = cancelInput;
        audio = context.getSystemService(AudioManager.class);
    }

    int takeState() {
        return mailbox.getAndUpdate(previous -> previous & ~INTERRUPTED);
    }

    private void publish(boolean granted, boolean interrupted) {
        int state = (granted ? GRANTED : 0) | (interrupted ? INTERRUPTED : 0)
                | (waitForInput ? WAIT_FOR_INPUT : 0);
        mailbox.getAndUpdate(previous -> state | (previous & INTERRUPTED));
    }

    private void release() {
        // Ignore queued callbacks from a previous activity or output route.
        ++generation;
        AudioFocusRequest old = request;
        request = null;
        if (old != null) audio.abandonAudioFocusRequest(old);
    }

    private void interrupt(boolean requireInput) {
        cancelInput.run();
        waitForInput = requireInput;
        publish(false, true);
        if (requireInput) release();
    }

    private final BroadcastReceiver noisy = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) {
            if (resumed && enabled && request != null &&
                    AudioManager.ACTION_AUDIO_BECOMING_NOISY.equals(intent.getAction())) {
                // Do not restart the jukebox on the loudspeaker after unplugging headphones.
                interrupt(true);
            }
        }
    };

    private void onFocus(int change) {
        switch (change) {
            case AudioManager.AUDIOFOCUS_GAIN:
                publish(true, false);
                break;
            case AudioManager.AUDIOFOCUS_LOSS:
                interrupt(true);
                break;
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT:
                interrupt(false);
                break;
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK:
                // Android normally ducks on its own. If a callback is delivered,
                // yield the sound without pausing every time TalkBack speaks.
                publish(false, false);
                break;
        }
    }

    private void acquire() {
        if (!resumed || !enabled || request != null || audio == null) return;
        if (waitForInput) {
            publish(false, false);
            return;
        }
        int token = ++generation;
        request = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(new AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_GAME)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build())
                .setAcceptsDelayedFocusGain(true)
                .setOnAudioFocusChangeListener(change -> {
                    if (token == generation && resumed && enabled) onFocus(change);
                }).build();
        int result = audio.requestAudioFocus(request);
        if (result == AudioManager.AUDIOFOCUS_REQUEST_FAILED) {
            // Keep the game playable in silence. Retry on a deliberate input.
            waitForInput = true;
            release();
        }
        publish(result == AudioManager.AUDIOFOCUS_REQUEST_GRANTED, false);
    }

    void retryAfterInput() {
        if (!resumed || !enabled || !waitForInput || (mailbox.get() & INTERRUPTED) != 0) return;
        waitForInput = false;
        acquire();
    }

    void setEnabled(boolean value) {
        if (enabled == value) return;
        enabled = value;
        if (enabled) {
            // Enabling a previously muted game is itself a deliberate action.
            waitForInput = false;
            acquire();
        } else {
            publish(false, false);
            release();
        }
    }

    void resume() {
        if (resumed) return;
        resumed = true;
        IntentFilter filter = new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY);
        if (Build.VERSION.SDK_INT >= 33)
            context.registerReceiver(noisy, filter, Context.RECEIVER_NOT_EXPORTED);
        else
            context.registerReceiver(noisy, filter);
        acquire();
    }

    void pause() {
        if (!resumed) return;
        resumed = false;
        mailbox.set(0);
        release();
        context.unregisterReceiver(noisy);
    }
}
