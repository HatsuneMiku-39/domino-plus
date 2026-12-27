# Live sync

**Works with FL Studio only (for now).**

What you write in Domino appears in FL Studio by itself: every Domino channel has its own
pattern in FL ("Domino A01", "Domino A02", …), and all of them are already placed in the song.
You pick the instruments in FL and write in Domino. Nothing has to be recorded. Notes you change
in FL go back to Domino when you save the project.

It is new, so **try it with a copy of your song**.

![Domino inside the Domino Live plugin](../images/domino-live.png)

## Setup

You need FL Studio 2026 (64-bit) and the [normal setup](../README.md#setup) with
[FL's script](../README.md#fl-studio). Live sync uses them for the tempo,
controllers and pitch bend.

1. Close FL Studio and double-click `setup\fl-studio-setup.cmd`. If Windows asks for permission,
   click **Yes**.
2. In FL, click **File → New from template → Domino** and take one of these:

   | Template | Channels |
   | --- | --- |
   | Domino Live A1-A16 | 16 |
   | Domino Live A1-B16 | 32 |
   | Domino Live A1-D16 | 64 |

3. In the mixer, click **Domino Live** on the track of the same name. Live sync is on. If it
   asks, press **Open Domino** and pick `domino\Domino.exe`.
4. Put your instruments on the channels `A01`, `A02`, … and write in Domino.

**By hand,** if the setup can't do it: copy the folder `live-sync\dist\Domino Live` into FL Studio's
`Plugins\Fruity\Effects` folder (for example
`C:\Program Files\Image-Line\FL Studio 2026\Plugins\Fruity\Effects`), and the folders in
`live-sync\fl-studio-templates` into
`Documents\Image-Line\FL Studio\Projects\Templates\Domino`. Restart FL Studio.

**On and off:** live sync is on when you open Domino Live. **Live sync** in its **Domino+**
menu is the switch, and the project remembers it. Without Domino Live, Domino runs as always.

![The Domino+ menu](../images/domino-plus-menu.png)

## Good to know

- **Playing:** press play in Domino or in FL, both run together. Jumping and looping in Domino
  work too. FL plays the notes; Domino keeps them to itself, so nothing sounds twice.
- **Changing notes in FL:** edit a "Domino …" pattern in the piano roll and save the project
  (Ctrl+S). The changes appear in Domino, and one undo there takes them back. Until you save,
  Domino doesn't overwrite that channel. The pattern decides: open "Domino A03" and its channel is
  selected for you. Notes in it that are on the catcher or another Domino channel count as A03 too
  and are moved there.
- **⚠ A03 was changed in FL and in Domino:** the same notes were changed in both. Choose
  **Use Domino's** or **Use FL's**.
- **⚠ The notes in "Domino A03" are not on its channel:** they are on a channel of your own. Draw
  them on channel A03.
- **⚠ Domino has no track for A05:** add a track with that channel in Domino.
- **⚠ B03 has notes, but this FL project only goes up to A16:** Domino uses a channel the
  project doesn't have. Start with a larger template; channels can't be added automatically.
- **Your MIDI keyboard:** only one program at a time can use it, and FL takes it when it starts.
  Click **MIDI Controller** in Domino's menu bar and pick your controller:
  FL lets go and Domino gets it. *None* gives it back, and so does closing Domino.
- **Mute and solo** in Domino count: muted tracks are empty in FL.
- **A new project stays empty** when Domino still has a song open, until you press **Use this
  song**. With File → New in Domino you start an empty song instead.
- **Save both:** the FL project and the Domino song. If Domino opens an older version of the song,
  FL gets that one.
- **Another song:** a project remembers its Domino song. If Domino has a different one open,
  nothing is changed until you press **Use this song**.
- The **Domino+** menu at the top has all settings. **Live sync** turns it off and on,
  **Send everything again** writes all parts again.
- Keep the names of the channels, mixer tracks and "Domino …" patterns: they are how the
  plugin finds them. Everything else in the project is yours; the plugin never touches it.

## Limits

- FL → Domino happens when you save, not while you edit: FL doesn't let plugins read the piano roll.
- Only notes go back: position, length, key and velocity. Panning, slides and other things only FL
  has are lost when Domino changes that channel.
- Domino has 480 ticks per beat, FL's templates 960: notes are rounded to Domino's.
- Steps clicked in the channel rack also need a save first; before that, a change in Domino
  replaces them.
- Controllers and pitch bend are sent live while Domino plays. They are not stored in the FL
  project, so audio exported from FL has the notes but not these.
- *Play Track*, *Play Bar* and *Loop Bar* are played by Domino alone, FL's song stands still.
- FL has one tempo for the whole project and doesn't get Domino's time signatures.
- Every update is a step in FL's undo list.
- Only for FL Studio 2026 and the included Domino 1.45 (64-bit).

## How far it is tested

With the real FL Studio 2026 and Domino 1.45, notes compared in the saved FL project: random
songs with up to 30,000 notes in 64 channels, edits, undo, mute, starting, stopping, jumping and
looping from both sides, saving and reopening, and notes changed in FL, in Domino and in both.
FL's edits were made by a script and with simulated mouse clicks, not by hand. The MIDI cables
between them were simulated, and no instruments were loaded. If something goes wrong, please
[open an issue](https://github.com/HatsuneMiku-39/domino-plus/issues).
