package net.nemesispact.nativegame;

import android.content.Context;
import android.media.AudioManager;
import android.os.Build;

import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;

import static android.media.AudioManager.*;

/**
 * Runs production PactAudioFocus with deterministic Java callbacks. This verifies the
 * Java-to-native mailbox contract only. No Android runtime, audio device or UI is used.
 */
public final class PactAudioFocusTest {
    // Bits consumed by syncPhoneAudio in native/android/main.cpp.
    private static final int GRANTED = 1, INTERRUPTED = 2, WAIT_FOR_INPUT = 4;
    private static final ExecutorService reader = Executors.newSingleThreadExecutor();
    private static int scenarios, checks;

    private static void check(boolean result, String detail) {
        ++checks;
        if (!result) throw new AssertionError("Simulated SDK " + Build.VERSION.SDK_INT + " / " + detail);
    }

    private static final class Session implements AutoCloseable {
        final AudioManager audio;
        final Context context;
        final PactAudioFocus focus;
        int cancelled;

        Session() { this(new AudioManager()); }
        Session(AudioManager manager) {
            audio = manager;
            context = new Context(manager);
            focus = new PactAudioFocus(context, () -> ++cancelled);
        }

        void play() throws Exception {
            focus.resume();
            focus.setEnabled(true);
            expect(GRANTED, "foreground grant");
        }

        void expect(int state, String detail) throws Exception {
            // Like the NDK looper, inspect the mailbox off the callback thread.
            int received = reader.submit(focus::takeState).get(5, TimeUnit.SECONDS);
            check(received == state, detail + " expected " + state + ", got " + received);
        }

        @Override public void close() {
            focus.pause();
            focus.pause();
            check(context.registrations > 0 && context.registrations == context.removals, "receiver leaked");
            check(context.flags == (Build.VERSION.SDK_INT >= 33 ? Context.RECEIVER_NOT_EXPORTED : 0),
                    "wrong receiver registration overload or flags");
            check(audio == null || (!audio.hasRequest() && audio.requests == audio.abandons), "focus leaked");
            ++scenarios;
        }
    }

    private static void preferencesAndLifecycle() throws Exception {
        try (Session s = new Session()) {
            s.focus.resume();
            s.focus.resume();
            s.focus.setEnabled(false);
            s.context.unplug();
            check(s.context.registrations == 1 && s.audio.requests == 0 && s.cancelled == 0,
                    "muted startup requested focus or reacted to an unplug");
            s.focus.setEnabled(true);
            s.focus.setEnabled(true);
            s.focus.retryAfterInput();
            s.expect(GRANTED, "unmute");
            check(s.audio.requests == 1, "repeated enable");
            OnAudioFocusChangeListener old = s.audio.listener();
            s.focus.setEnabled(false);
            old.onAudioFocusChange(AUDIOFOCUS_GAIN);
            s.context.unplug();
            s.expect(0, "mute ignored late gain");
            check(!s.audio.hasRequest() && s.cancelled == 0, "mute did not release ownership");
            s.focus.pause();
            s.focus.setEnabled(true);
            s.expect(0, "background enable");
            check(!s.audio.hasRequest(), "stole focus in background");
            s.focus.resume();
            old.onAudioFocusChange(AUDIOFOCUS_LOSS);
            s.expect(GRANTED, "new session ignored stale loss");
            check(s.cancelled == 0, "old session cancelled active controls");
        }
    }

    private static void delayedAndDenied() throws Exception {
        try (Session s = new Session()) {
            s.audio.result = AUDIOFOCUS_REQUEST_DELAYED;
            s.focus.setEnabled(true);
            s.focus.resume();
            s.expect(0, "another app holds audio");
            s.focus.retryAfterInput();
            check(s.audio.requests == 1 && s.audio.hasRequest(), "stacked delayed requests");
            s.audio.emit(AUDIOFOCUS_GAIN);
            s.expect(GRANTED, "delayed grant");
            check(s.cancelled == 0, "delayed startup interrupted flight");
        }
        try (Session s = new Session()) {
            s.audio.result = AUDIOFOCUS_REQUEST_FAILED;
            s.focus.resume();
            s.focus.setEnabled(true);
            s.expect(WAIT_FOR_INPUT, "denied startup");
            check(!s.audio.hasRequest() && s.cancelled == 0, "denial paused the game");
            s.focus.pause();
            s.focus.resume();
            s.expect(WAIT_FOR_INPUT, "denial remembered");
            check(s.audio.requests == 1, "background round trip retried denied focus");
            s.audio.result = AUDIOFOCUS_REQUEST_GRANTED;
            s.focus.retryAfterInput();
            s.expect(GRANTED, "retry after denial");
        }
    }

    private static void competingPlayback() throws Exception {
        try (Session s = new Session()) {
            s.play();
            s.audio.emit(AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK);
            s.expect(0, "duck callback");
            check(s.cancelled == 0, "ducking paused combat");
            s.audio.emit(AUDIOFOCUS_GAIN);
            s.expect(GRANTED, "duck ended");
            s.audio.emit(AUDIOFOCUS_LOSS_TRANSIENT);
            s.expect(INTERRUPTED, "transient loss");
            s.expect(0, "interruption consumed just once");
            s.focus.retryAfterInput();
            check(s.audio.requests == 1 && s.audio.hasRequest(), "took focus back during interruption");
            s.audio.emit(AUDIOFOCUS_GAIN);
            s.expect(GRANTED, "transient grant");
            for (int i = 0; i < 64; ++i) {
                s.audio.emit(AUDIOFOCUS_LOSS_TRANSIENT);
                s.audio.emit(AUDIOFOCUS_GAIN);
                s.expect(GRANTED | INTERRUPTED, "rapid loss/gain lost pause edge");
                s.expect(GRANTED, "rapid loss/gain repeated pause edge");
            }
            check(s.cancelled == 65, "wrong input cancellation count");
        }
        try (Session s = new Session()) {
            s.play();
            OnAudioFocusChangeListener old = s.audio.listener();
            s.audio.emit(AUDIOFOCUS_LOSS);
            s.focus.retryAfterInput();
            old.onAudioFocusChange(AUDIOFOCUS_GAIN);
            s.expect(INTERRUPTED | WAIT_FOR_INPUT, "permanent loss");
            s.expect(WAIT_FOR_INPUT, "permanent loss requires user");
            check(s.cancelled == 1 && !s.audio.hasRequest(), "retried before native observed loss");
            s.focus.retryAfterInput();
            old.onAudioFocusChange(AUDIOFOCUS_LOSS);
            s.expect(GRANTED, "new request after explicit retry");
            check(s.audio.requests == 2 && s.cancelled == 1, "old interruption affected new request");
        }
    }

    private static void outputRoute() throws Exception {
        try (Session s = new Session()) {
            s.play();
            OnAudioFocusChangeListener old = s.audio.listener();
            s.context.unplug();
            s.context.unplug();
            s.focus.retryAfterInput();
            s.expect(INTERRUPTED | WAIT_FOR_INPUT, "headphones unplugged");
            check(!s.audio.hasRequest() && s.cancelled == 1, "duplicate disconnect or automatic replay");
            s.focus.pause();
            s.context.unplug();
            old.onAudioFocusChange(AUDIOFOCUS_GAIN);
            s.expect(0, "late route callback in background");
            s.focus.resume();
            s.expect(WAIT_FOR_INPUT, "foreground after unplug");
            check(s.audio.requests == 1, "unexpected speaker playback after resume");
            s.focus.retryAfterInput();
            s.expect(GRANTED, "deliberate input after unplug");
        }
        try (Session s = new Session()) {
            s.play();
            OnAudioFocusChangeListener old = s.audio.listener();
            s.audio.emit(AUDIOFOCUS_LOSS_TRANSIENT);
            s.context.unplug();
            old.onAudioFocusChange(AUDIOFOCUS_GAIN);
            s.expect(INTERRUPTED | WAIT_FOR_INPUT, "unplug during competing playback");
            check(!s.audio.hasRequest(), "old route restored output");
            s.focus.setEnabled(false);
            s.focus.setEnabled(true);
            s.expect(GRANTED, "explicit unmute after unplug");
        }
    }

    private static void missingService() throws Exception {
        try (Session s = new Session(null)) {
            s.focus.setEnabled(true);
            s.focus.resume();
            s.context.unplug();
            s.focus.retryAfterInput();
            s.expect(0, "no audio service");
            check(s.cancelled == 0, "missing service paused the game");
        }
    }

    public static void main(String[] args) throws Exception {
        try {
            for (int sdk : new int[]{26, 32, 33, 36}) {
                Build.VERSION.SDK_INT = sdk;
                preferencesAndLifecycle();
                delayedAndDenied();
                competingPlayback();
                outputRoute();
                missingService();
            }
            System.out.println("PASS Java audio focus mailbox / " + scenarios + " scenarios / " + checks
                    + " checks / simulated SDK branches 26, 32, 33, 36");
            System.out.println("Host JVM with behavioral stubs. No device or audio playback was tested.");
        } finally {
            reader.shutdownNow();
        }
    }
}
