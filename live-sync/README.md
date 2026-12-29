# Live sync

**Works with FL Studio only (for now).**

What you write in Domino appears in FL Studio by itself: every Domino channel has its own
pattern in FL (`A01`, `A02`, …), and all of them are already placed in the song.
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
2. Shortest way: in Domino, click **Domino+ → FL Studio → Launch Domino template** and pick a **Domino Live** size.
   It makes an FL project for your song and connects. A larger one leaves room for more tracks later. Then go on with step 4.

   Or in FL, click **File → New from template → Domino** and take one of these:

   | Template | Channels |
   | --- | --- |
   | Domino Live A1-A16 | 16 |
   | Domino Live A1-B16 | 32 |
   | Domino Live A1-D16 | 64 |

3. In Domino, click **Domino+ → FL Studio → Connect Domino Live**.
4. Put your instruments on the channels `A01`, `A02`, … and write in Domino.

**Next time,** open your song in Domino and click **Domino+ → FL Studio → Open "your project.flp"**. It opens
the FL project you last saved with this song, wherever it is, and connects. Or open the project in FL yourself
and click **Connect Domino Live**.

**In a project you already have:** in the mixer, add the effect **Domino Live** to any track, then click
**Connect Domino Live** in Domino. For each Domino channel, name an FL channel and a pattern
`A01` (port A, channel 1), `A02`, …, and place the pattern in the playlist. The dot's menu
says what is still missing. In FL you can add to the names (`A01 Bass`).

**By hand,** if the setup can't do it: copy the folder `live-sync\dist\Domino Live` into FL Studio's
`Plugins\Fruity\Effects` folder (for example
`C:\Program Files\Image-Line\FL Studio 2026\Plugins\Fruity\Effects`), and the folders in
`live-sync\fl-studio-templates` into
`Documents\Image-Line\FL Studio\Projects\Templates\Domino`. Restart FL Studio.

**The dot** right of **Domino+** in Domino shows the connection. Point at it or click it to see what is going on, for
**Send everything again** and **Disconnect**.

- **Grey:** waiting for FL Studio. Open a Domino Live project there.
- **Green:** connected.
- **Red:** not in sync. The first line in its menu says why.

**Track names:** name a track in Domino (`Bass`), and its FL channel and pattern are called
`A01 Bass`. Live sync finds them by the `A01`. If you pick an instrument in FL, the channel is called
`A01 FLEX`, for example.

Until you connect, nothing of live sync runs in Domino. Domino can also be inside FL: in the mixer, click
**Domino Live** on the track of the same name. It then connects by itself. If it asks, press
**Open Domino** and pick `domino\Domino.exe`.

## Good to know

- **Playing:** press play in Domino or in FL, both run together. Jumping and looping in Domino
  work too. FL plays the notes; Domino keeps them to itself, so nothing sounds twice.
- **Changing notes in FL:** edit a pattern like `A03` in the piano roll and save the project
  (Ctrl+S). The changes appear in Domino, and one undo there takes them back. Until you save,
  Domino doesn't overwrite that channel. The pattern decides: open `A03` and its channel is
  selected for you. Notes in it that are on the catcher or another Domino channel count as A03 too
  and are moved there.
- **⚠ A03 was changed in FL and in Domino:** the same notes were changed in both. Choose
  **Use Domino's** or **Use FL's** at the red dot.
- **⚠ The notes in the pattern A03 are not on its channel:** they are on a channel of your own. Draw
  them on channel A03.
- **⚠ Domino has no track for A05:** add a track with that channel in Domino.
- **⚠ B03 has notes, but this FL project only goes up to A16:** Domino uses a channel the
  project doesn't have. Start with a larger template; channels can't be added automatically.
- **Your MIDI keyboard:** only one program at a time can use it, and FL takes it when it starts.
  Click **MIDI Controller** in Domino's menu bar and pick your controller:
  FL lets go and Domino gets it. *None* gives it back, and so does closing Domino.
- **Mute and solo** in Domino count: muted tracks are empty in FL.
- **Several Dominos:** only one is connected, the one where you clicked **Connect Domino Live** last.
- **Domino inside a new FL project:** the project stays empty when Domino still has a song open, until you
  click **Use this song** at the red dot. With File → New in Domino you start an empty song instead.
- **Save both:** the FL project and the Domino song. If Domino opens an older version of the song,
  FL gets that one.
- **Another song:** a project remembers its Domino song. If Domino has a different one open,
  nothing is changed until you click **Use this song** at the red dot.
- Keep the `A01` at the start of the names of channels, mixer tracks and patterns: it is how the
  plugin finds them. Don't give patterns of your own such names. Everything else in the project is
  yours; the plugin never touches it.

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
