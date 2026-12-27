# Talkback

A window, a command line and a PipeWire engine in one Blood binary. README.md says what it does.

## Changing the user's sound

Use the command line, never edit `settings.json` by hand. An open window shows what you changed, with Undo.

- `build/talkback status` (or `status --json`) first. `build/talkback keys` lists every setting with its range.
- `build/talkback eq add bell 300 -4`, `eq set 2 -3 250`, `set comp.starts-at -20`, `send Zen on`. `help` has the rest.
- Small steps: 2 to 4 dB at a time, then ask how it sounds. `build/talkback undo` takes back the last command.
- Before a bigger rework: `build/talkback preset save before`.
- `build/talkback listen 30` hears them talk for 30 seconds, measures it, and suggests commands (`--json` for numbers).
  It changes nothing and saves no sound.
- `on` and `off` change what other people hear right now. Ask first if a call may be going on.

### "Listen to me and make me sound better"

1. `status`, then `preset save before`.
2. Tell them to talk normally for the whole time, then `listen 30`. A notification marks start and end, so they
   don't have to watch the terminal. Only listen when they asked for it.
3. Run the suggested commands you agree with, one by one. They work live, also in the middle of a call. Say what
   you changed. `sent` against `mic` in one report shows what the steps do; two reports differ by a few dB anyway,
   because people say different things. Only trust "sharp s sounds" when two takes in a row say it.
4. `listen 30` again. Two or three rounds are plenty; stop at "Nothing stands out", or when the numbers only wobble.
5. Ask how it sounds. Numbers find what is off; whether it is nice is for them and their friends to say. Their word
   wins over the report. If it got worse: `preset load before`.
6. `preset save <a name they like>`.

## Working on the code

Blood is young and changes fast; the version is pinned to 0.0.25. `tools/blood guide <topic>`
explains the language. Always go through `tools/blood`, it sets up the C compiler.

```
tools/blood check --all-errors
tools/blood test 'talkback.*'
tools/test-bleed
tools/build
build/talkback --demo EQ --headless-render out.png --frames 60     # also Gain Noise Gate Comp Limit Mix Menu Note
build/talkback --page Mix                                          # the real window, opened on the Mix
build/talkback --demo Mix --colors some/scheme.json                # another theme
```

`pkg/` is a fetched copy of the toolkit; never edit it. Run with another `XDG_CONFIG_HOME` to leave
the user's settings alone. The engine is one per user either way, so check `status` before `on`.

| File | What it is |
|---|---|
| `settings` | every setting, its range and wording, scenes, the JSON file |
| `sound` | loudness and EQ math behind the pictures |
| `state`, `view`, `picture`, `theme` | the window: what it knows, its layout, the graph, the colors |
| `main`, `demo` | window loop, made-up sound |
| `ear`, `levels`, `icons` | live mic reader, live loudness per program, app icons |
| `chain` | settings to PipeWire effects |
| `../bleed/` | the plugin that takes the speakers out of the mic, plain C, loaded by PipeWire |
| `graph`, `wires` | what PipeWire is running, and which links to make or cut |
| `engine`, `store` | the service, and the files |
| `cli`, `commands` | the command line |
| `listen`, `measure` | `talkback listen`: recording three spots at once into memory, and the math and advice about it |
| `indicator`, `../tray/` | the icon in the bar: `talkback tray`, started by the engine; `tray.c` is the D-Bus side |

The rules that matter:

- `state.act` is the only place a click changes anything; `cli.edit` is the same for commands. Both are plain
  functions with tests. `state_tests` clicks through the real layout.
- `wires.plan` is a pure function from (graph, settings) to links. Discord must never reach the virtual mic.
- The engine never touches the default devices, and `off` must put back whatever it moved.
- A pin (`target.object`) only works with the node's serial number and type `Spa:Id`.
- Start long-running programs with `engine.helper`, so they end with us even after a crash.
- The speakers' sound for Bleed must never contain the user's own voice (`wires.playing`), or it removes them.
- In a filter chain a port feeds the next effect or the outside, never both; PipeWire then stays silent. Unit tests
  do not see that, so listen to `talkback.out` after changing `chain.config`.
- `measure.USUAL` and the "good" ranges come from 30 s each of 41 LibriVox readers, run through the same math (4096
  samples, third octaves, middle one aligned from 200 Hz to 4 kHz). Change the math and they have to be measured again.
- `talkback listen` never writes sound to disk. Keep it that way.
- The picture in the window is a model of the effects, not a recording of the output. Only Bleed shows the real thing. Keep `sound` and `chain` in step.

## Looks

Calm. One background, one accent from the theme, few words, nothing that moves unless sound does. Every
setting is a labelled slider with its value. Show a screenshot before and after changing the layout.
