package android.media;

public final class AudioFocusRequest {
    final int gain;
    final AudioAttributes attributes;
    final boolean delayed;
    final AudioManager.OnAudioFocusChangeListener listener;

    private AudioFocusRequest(Builder builder) {
        gain = builder.gain;
        attributes = builder.attributes;
        delayed = builder.delayed;
        listener = builder.listener;
    }

    public static final class Builder {
        private final int gain;
        private AudioAttributes attributes;
        private boolean delayed;
        private AudioManager.OnAudioFocusChangeListener listener;
        public Builder(int gain) { this.gain = gain; }
        public Builder setAudioAttributes(AudioAttributes value) { attributes = value; return this; }
        public Builder setAcceptsDelayedFocusGain(boolean value) { delayed = value; return this; }
        public Builder setOnAudioFocusChangeListener(AudioManager.OnAudioFocusChangeListener value) {
            listener = value;
            return this;
        }
        public AudioFocusRequest build() { return new AudioFocusRequest(this); }
    }
}
