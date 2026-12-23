package android.media;

public final class AudioAttributes {
    public static final int USAGE_GAME = 14, CONTENT_TYPE_MUSIC = 2;
    final int usage, content;

    private AudioAttributes(Builder builder) {
        usage = builder.usage;
        content = builder.content;
    }

    public static final class Builder {
        private int usage, content;
        public Builder setUsage(int value) { usage = value; return this; }
        public Builder setContentType(int value) { content = value; return this; }
        public AudioAttributes build() { return new AudioAttributes(this); }
    }
}
