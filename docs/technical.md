# Technical notes

Domino's own files are not changed. Everything is in a few extra files that Domino loads when it starts, and in a
script and a plugin for FL Studio.

```
Domino  -- notes, controllers: loopMIDI 1 to 16 -->  FL's channels, FL script (one copy per port)
        <- time code, tempo, play, stop: SysEx --->  FL script (port 17)
        <- notes for live sync: shared memory ---->  Domino Live plugin
```

| Part | Source | Built file |
| --- | --- | --- |
| Loader | `domino-addon\loader` | `domino\version.dll` |
| Domino Link | `domino-addon\domino-link` | `domino\addons\Domino Link.dll` |
| Themes | `domino-addon\domino-themes` | `domino\addons\Domino Themes.dll` |
| Size | `domino-addon\domino-size` | `domino\addons\Domino Size.dll` |
| Live sync, Domino's half | `domino-addon\domino-live` | `domino\addons\Domino Live.dll` |
| Live sync, FL's half | `live-sync\src` | `live-sync\dist\Domino Live` |
| Domino Window | `fl-plugin\src` | `vst-plugin\Domino Window.dll` |
| FL script | `setup\fl-studio-script` | |
| FL templates | `tools\template-maker` | `setup\fl-studio-templates`, `live-sync\fl-studio-templates` |

## Loading

Domino uses Windows' `version.dll`. Windows looks in the program's own folder first, so it takes ours, which passes
everything on to the real one. It loads the add-ons at the first call of Domino's start code.

The add-ons change Domino only in memory. They replace entries in the table of Windows functions that Domino calls,
and one entry in Domino's list of commands (Play/Stop, for the pre-roll). They find the places inside Domino by the
code around them. If the code looks different, that feature stays off.

## Pre-roll and tempo

Play first moves the playhead back, then calls Domino's own Play. After Stop, a timer puts the playhead back.

Domino has no message for its tempo, but it sends a MIDI clock. The add-on measures it and sends the result as SysEx.
A clock needs a beat to be measured, so when you press Play, the add-on asks Domino for the tempo at that position and
FL has it before it starts.

## The FL script

FL runs one copy per MIDI port.

**On `SysEx`** it reads Domino's MIDI Time Code and drives FL's transport. Domino never says "stop", so the script
takes 200 ms of silence for it. In the other direction it sends MMC commands (locate, play, stop).

**On `1` to `16`** it hands controllers and pitch bend to the instruments. FL tells a script the port of a channel, but
not its MIDI channel. So the script watches which channels become loud when notes come in, and rules out the others.
With 16 instruments on mixed-up inputs, all were found after 4.4 seconds of a dense song.

The names in Domino's menu bar also come from the script: Domino asks on `SysEx` every 2 seconds and when you select
another track.

Domino's messages start with `F0 7D`:

| Bytes | Direction | Meaning |
| --- | --- | --- |
| `10 b1 b2 b3` | to FL | tempo, BPM × 100 in 3 × 7 bits |
| `11 b1 b2` | to FL | recording offset in ms |
| `12 n` | to FL | live sync moves FL now (1) or not (0) |
| `13 b1 b2 b3` | to FL | tempo at the playhead while Domino is stopped |
| `14 n` | to FL, ports 1 to 16 | when to select the catcher |
| `15 …` | to Domino | names of the instrument and the selected channel |
| `17 port channel n` | to FL | asks for these names, or to select the catcher |
| `18 …` | inside FL | what the copies on 1 to 16 tell the one on `SysEx` |

One trap: `OnMidiIn` must not call FL functions while SysEx comes in. FL's MIDI thread then waits for its window and the
window for the MIDI thread, and FL freezes. The script notes the message and does the work in `OnIdle`.

## loopMIDI

Without its ports Domino is silent, but no function fails. So a thread looks every 2 seconds whether the ports are
there. Every 30 seconds, never while Domino plays, it sends an *active sensing* byte (`FE`) through every port and
waits for it at the other end. After two rounds without an answer the port counts as blocked. All of it is in
`loop_status.h`, so that it can be taken out if something replaces loopMIDI.

## Themes

Domino draws into a hidden picture as always, then the add-on changes the colors and shows it. The piano roll and the
lists have few fixed colors, so each part gets exactly the color of the theme. Icons are marked and left out. With
*Normal*, everything is passed on unchanged and Domino looks the same dot for dot.

A theme is a text file with colors like `Notes=3D80DF`, see `domino\themes\Dark.ini`.

## Size

Windows can't enlarge a single program sharply. So Domino believes it still has its normal size and draws into a hidden
picture. The add-on shows that enlarged and converts the mouse and all window positions both ways.

Enlarged text would be blurry. The add-on remembers every letter that Domino writes, takes it out of the picture and
writes it again with a larger font. Fonts made of pixels stay pixels. At 100 % the add-on does nothing.

## Live sync

`Domino Live.dll` is only loaded when you click **Connect Domino Live** or open Domino inside FL.

- **Reading Domino:** after a change, the add-on lets Domino save the song into a temporary file and reads that. 100,000
  notes take about 0.1 s.
- **Writing to FL:** the plugin replaces the notes of a whole pattern. It only touches patterns with a name like `A01`.
  FL doesn't let plugins add channels or place patterns in the playlist, which is why there are templates.
- **Reading FL:** a plugin can't read FL's piano roll. So the plugin reads the project file after you save. That is why
  changes from FL come at that moment.
- **Merging:** the plugin compares three states: what FL got last, what FL has now and what Domino has. Only
  differences go to Domino, as one undo step. If the same notes changed in both, it asks.
- **Playing:** Domino reports starts, jumps and loops. FL follows about 15 ms later and plays the notes, Domino holds its
  own back.

Which FL project belongs to a song is in the registry, `HKCU\Software\Domino Link\Projects`.

## Speed

Measured on one PC with the same song, without FL Studio:

| | Domino | Domino+ | Domino+, Dark, 150 % |
| --- | --- | --- | --- |
| Start | 0.47 s | 0.61 s | 0.79 s |
| Idle, of one core | 0.2 % | 1.0 % | 1.0 % |
| Playing, of one core | 6.4 % | 15.4 % | 22.4 % |
| Memory | 15 MB | 16 MB | 35 MB |

## Building

You need Visual Studio with the C++ tools.

- `domino-addon\build.cmd` builds the loader and the add-ons, then checks with a list of checksums that Domino's own
  files are original.
- `live-sync\build.cmd` builds the Domino Live plugin.
- `fl-plugin\build.cmd` builds the Domino Window plugin.
- `python make_template.py CD "Domino C1-D16.flp"` in `tools\template-maker` makes a template for other ports, with
  `--live` for live sync.

The version number is in `domino-addon\common\domino.h`. The test tools have their own
[page](../tools/README.md).
