# Talkback

Your mic, your mix. A calm window for shaping your voice and choosing what other people hear,
plus a command line that does the same things. Written in [Blood](https://github.com/anomalyco/blood),
runs on PipeWire.

## Use it

```
build/talkback          open the window and start the virtual mic; pick "Talkback" as the microphone in Discord
build/talkback on       start it without the window
build/talkback off      stop it; everything goes back to how it was
build/talkback help     every command
```

The switch at the top right turns the virtual mic on and off. It stays on when the window closes. While it is on there is a microphone in the bar's tray:
click it to open the window, right-click for "Hear myself", scenes and "Quit and turn mic off".
Turn off Discord's own noise suppression, echo cancellation and automatic gain when sending music.

- **Mic**: Bleed, Gain, Noise, Gate, EQ, Comp and Limit, in the order the sound goes through them.
  Drag the dotted line, the EQ dots or the sliders. Double-click the EQ to add or remove a dot.
- **Bleed** takes what your speakers or headphones play back out of your mic, with no added delay. It knows the exact
  sound, learns how the room changes it, and subtracts that. A moved mic or a turned volume knob takes it a second or two.
  FL Studio is left in while it is connected to your mic: it may be playing your own voice, and that must not be removed.
- **Mix**: how loud each program is and how loud it plays right now, whether you hear it, and whether other people hear it.
- **Scenes**: Just talking, Freestyle (FL Studio and Zen go out too), Game night.

**Listening.** `build/talkback listen 30` hears you talk for 30 seconds and compares your voice with a usual one: loudness, how
far soft and loud words are apart, the room between words, sharp s sounds and tone. It ends with commands worth trying.
The recording only exists in memory. Made for asking an agent: "listen to me and make me sound better".

The colors follow the desktop theme (`~/.local/state/caelestia/scheme.json`).
Noise needs the package `noise-suppression-for-voice`. Gate, Comp and Limit need `lsp-plugins-ladspa`.
App icons need ImageMagick; without it you see letters.

## Build it

```
tools/setup        once: fetches the window toolkit into pkg/
tools/build        makes build/talkback and build/talkback-bleed.so, which belong together
```

Needs a C compiler, libsystemd (for the tray icon), Blood 0.0.25 in `~/.local/blood` and wgpu-native in `~/.local/wgpu-native`.

## Where things are

| | |
|---|---|
| Settings | `~/.config/talkback/settings.json`, the version before the last command in `settings.prev.json` |
| Presets | `~/.config/talkback/presets/` |
| Engine | user service `talkback.service`, made by `talkback on` and gone after `talkback off`; log: `journalctl --user -u talkback` |
