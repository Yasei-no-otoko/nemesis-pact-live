# Android audio focus regression

Run from the repository root with PowerShell and a local JDK 17. The optional `-JavaHome` parameter selects a JDK explicitly.

```powershell
& .\native\tests\android_audio_focus\run.ps1
```

The script compiles the [production focus controller](../../android/app/src/main/java/net/nemesispact/nativegame/PactAudioFocus.java) together with the small Android test doubles in this directory. Generated classes go to `.work/premium-qa/audio-focus/classes/`. No Gradle, Android SDK, account or network access is required.

Eight scenarios run for each simulated SDK value 26, 32, 33 and 36. The SDK values exercise both receiver registration branches on the host JVM. The test delivers callbacks in a fixed order on one thread and reads the controller's state from a separate thread.

- Muting, unmuting and backgrounding retain a single active receiver and release unused focus.
- Delayed and denied requests leave the game playable without sound.
- Transient interruptions keep a single pause signal even when focus returns before the next poll. Ducking has no pause signal.
- Permanent loss and unplug wait for explicit input. An old focus callback cannot restart playback.
- Unplug during transient loss, resume after unplug, and missing audio service are covered.

The suite checks the Java mailbox values expected by the Android game loop. It does not launch a NativeActivity, execute JNI, validate Android system behavior or listen to playback. Device QA still needs to confirm that a real interruption pauses combat, that focus restoration leaves the pilot on Pause, and that disconnecting a headset in the sound room keeps the speaker quiet until a new input.
