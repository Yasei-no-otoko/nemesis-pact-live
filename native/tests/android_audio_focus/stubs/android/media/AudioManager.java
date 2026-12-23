package android.media;

/** Simulates callback delivery, including late callbacks after focus abandonment. */
public final class AudioManager {
    public static final String ACTION_AUDIO_BECOMING_NOISY = "android.media.AUDIO_BECOMING_NOISY";
    public static final int AUDIOFOCUS_GAIN = 1, AUDIOFOCUS_LOSS = -1,
            AUDIOFOCUS_LOSS_TRANSIENT = -2, AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK = -3;
    public static final int AUDIOFOCUS_REQUEST_FAILED = 0, AUDIOFOCUS_REQUEST_GRANTED = 1,
            AUDIOFOCUS_REQUEST_DELAYED = 2;
    public interface OnAudioFocusChangeListener { void onAudioFocusChange(int change); }

    private AudioFocusRequest active;
    public int requests, abandons, result = AUDIOFOCUS_REQUEST_GRANTED;

    public int requestAudioFocus(AudioFocusRequest request) {
        if (active != null) throw new AssertionError("Duplicate focus request");
        if (request.gain != AUDIOFOCUS_GAIN || !request.delayed || request.listener == null ||
                request.attributes.usage != AudioAttributes.USAGE_GAME ||
                request.attributes.content != AudioAttributes.CONTENT_TYPE_MUSIC)
            throw new AssertionError("Unexpected request configuration");
        active = request;
        ++requests;
        return result;
    }

    public int abandonAudioFocusRequest(AudioFocusRequest request) {
        if (active == null || request != active) throw new AssertionError("Wrong focus request abandoned");
        active = null;
        ++abandons;
        return AUDIOFOCUS_REQUEST_GRANTED;
    }

    public OnAudioFocusChangeListener listener() {
        if (active == null) throw new AssertionError("Expected a pending or granted request");
        return active.listener;
    }

    public void emit(int change) { listener().onAudioFocusChange(change); }
    public boolean hasRequest() { return active != null; }
}
