# Details

What the [README](../README.md) leaves out. How it works inside is in the
[technical notes](technical.md).

- [loopMIDI](#loopmidi)
- [Domino's settings](#dominos-settings)
- [Themes](#themes)
- [Size](#size)
- [Your MIDI keyboard](#your-midi-keyboard)
- [FL Studio](#fl-studio)
- [Domino inside another program](#domino-inside-another-program)
- [Your own Domino](#your-own-domino)

## loopMIDI

Domino can only play into MIDI ports. loopMIDI makes ports that lead into another program instead of
a synthesizer.

| Port | What goes through it |
| --- | --- |
| `1` to `16` | the notes and controllers of Domino's ports A to P |
| `SysEx` | position, tempo, play and stop, for FL Studio |

The buttons in **Domino+ → Settings**:

- **Set up** adds the ports and starts loopMIDI. It has to be closed for that, Domino tells you when.
- **Check** sends a silent message through every port and looks for wrong settings in Domino.
- **Undo setup** removes these ports. Your own ones stay.

The line below them is green when everything works. If something is wrong, it is red, and a red dot in
the menu bar says the same:

| It says | What happened |
| --- | --- |
| loopMIDI is missing | It isn't installed, or Domino can't find it. |
| loopMIDI isn't running | Start it, then restart Domino. |
| loopMIDI ports are missing | Click **Set up**. |
| Restart Domino for loopMIDI | loopMIDI was started after Domino or restarted. |
| loopMIDI port is blocked | loopMIDI has muted a port, so nothing comes through. Restart loopMIDI, then Domino. |

You can also make the ports yourself. The names must be the same:

![loopMIDI with its ports](../images/loopmidi.png)

## Domino's settings

The first time, Domino asks to load the Domino+ settings. To load them again, click
**File → Import Preferences** and open `setup\domino-settings\DominoLink.dmc`. This replaces all of
Domino's preferences.

By hand, in **File → Preferences**:

- **MIDI-OUT:** port A is `1`, port B is `2`, and so on.
- **Synchronization:** *Enable MTC Master* with `SysEx` and 30 frames, *Enable MMC Slave* with `SysEx`
  and device ID 127, *Broadcast timing clock*.
- **MIDI-IN:** don't pick `1` to `16` there, or the notes run in a circle.

## Themes

**Domino+ → Settings → Theme** has Normal, Dark and your own themes. Click a color to change it. The small
Domino on the right shows where it is used: move the mouse over a name and that part blinks. In the color
window, **Standard** brings a color back.

![The theme window](../images/theme.png)

Changed colors are saved as `My theme`, so Dark stays as it is. **Save as** gives your theme a
name. Every theme is a file in `domino\themes`. You can copy it to another Domino+, edit it, or delete it
there.

Without the tick at **Use themes**, that part of Domino+ does nothing at all. Only this needs a restart,
picking another theme doesn't.

## Size

This is experimental and only works well at 200 %. You can also pick 125, 150 and 175 %, but there icons are blurry and
thin lines can look uneven, because a dot can't be split.

It makes all of Domino larger, also inside FL Studio. Domino restarts for it and opens your
song again. Only the title bar and Windows' own Open and Save windows keep their size.

## Your MIDI keyboard

Windows 10 gives a MIDI keyboard to one program at a time, and FL Studio takes it when it starts. Pick yours
under **MIDI Controller**: FL lets go of it and Domino gets it. **None** gives it back, and so does closing
Domino. FL's window may flicker, because Domino presses *Enable* in FL's MIDI settings for you.

With other programs, switch it off there first.

## FL Studio

FL Studio 2026 is tested most. FL Studio 21 works too, without live sync.

### What the setup does

**Run setup** starts `setup\fl-studio-setup.cmd`. It copies files into FL's folders and changes none of FL's
own:

| What | Where |
| --- | --- |
| Script | `Documents\Image-Line\FL Studio\Settings\Hardware\Domino Link` |
| Templates | `Documents\Image-Line\FL Studio\Projects\Templates\Domino` |
| Domino Live (FL 2026) | `Plugins\Fruity\Effects\Domino Live` in FL's program folder |

It also makes FL's MIDI settings: inputs `1` to `16` on the ports 1 to 16, `SysEx` as input and output on port
17, all inputs with the controller type *Domino Link (user)* and *Send master sync* off. Give your own keyboard a
port above 17.

After an update of Domino+, **Domino+ → FL Studio** says at the bottom if these files are outdated.

### Playing

| You do | What happens |
| --- | --- |
| Play in Domino | Domino starts a bit earlier (**Pre-roll**), FL plays along. After Stop, the playhead is back. |
| Play or Stop in FL | Domino does the same, without pre-roll. |
| Click somewhere else while playing | The other program jumps there too. |
| Record in FL and play | All instruments are recorded into the selected pattern. *Split by channel* in FL gives each its own. |

FL takes Domino's tempo, also when it changes in the song. FL doesn't record the tempo changes. For a song with
many of them, export a MIDI file from Domino at the end.

### Tracks and instruments

A channel in FL plays the port and MIDI channel at **Receive notes from**. The templates have that set.

FL gives notes that no channel takes to the selected channel. So that they don't end up on some instrument,
the templates have a silent channel, `catcher`. It is selected while Domino plays and while you work in
Domino. Afterwards your own channel is selected again. Without a catcher in your project, no channel is selected
meanwhile. You can switch it off for each case in **Domino+ → FL Studio**.

The right end of Domino's menu bar shows two things, for example `A2: FLEX | FL: catcher`: the instrument that
plays the selected track, and the channel that is selected in FL. **[Select catcher]** selects the catcher.
FL doesn't tell which channel listens to what, so an instrument shows up after its first notes, or right away if
its name starts with `A02`.

Modulation, pitch bend, volume and the other controllers go to the instrument that plays the notes. If two
instruments always play together, it can't tell them apart, and FL's hint bar says so. Put `A01` (port A, channel
1) in front of the name of one of them. Bank select, RPN and NRPN are left out. The sustain pedal is FL's own.

If pitch bend sounds wrong, set the same range in Domino, in the instrument and in the FL channel.

Leave the clip `end of song (keep)` at bar 500 in the templates. Without anything in the playlist, FL has no song position
that Domino could set.

### Recording offset

FL Studio 2026 records notes from Domino at the right place. FL Studio 21 puts them too early: set
**Domino+ → FL Studio → Recording offset** to 50 ms. Notes still early? Raise it. Late? Lower it. Set FL's snap to
*(none)* while you check, otherwise FL moves the notes to the grid.

### Live sync

Has its own [page](../live-sync/README.md).

## Domino inside another program

The plugin **Domino Window** shows Domino in a plugin window. The notes still go through loopMIDI, so do the
normal setup first.

1. Add the folder `vst-plugin` to the folders your program searches for VST plugins. In FL: **Options → Manage
   plugins**, add it under **Plugin search paths**, then click **Find installed plugins**.
2. Add **Domino Window** as an instrument.

It opens the Domino it came with. **Choose Domino** picks another one, **Pop Domino out** gives Domino its own window
again. Closing the plugin window doesn't close Domino.

If the music program crashes, Domino closes too. Domino's auto backup is saved first, if it is on.

It is a 64-bit VST2 plugin and only tested in FL Studio 2026, where you can use Domino Live instead.

## Your own Domino

Domino+ also works with a Domino 1.45 (64-bit) that you already have. Copy `version.dll` and the folders
`addons` and `themes` next to your `Domino.exe`. To remove it, delete them.

You can delete single parts too:

| File in `addons` | What it does |
| --- | --- |
| `Domino Link.dll` | settings page, menus, pre-roll, tempo, MIDI keyboard, FL Studio |
| `Domino Themes.dll` | themes |
| `Domino Size.dll` | size |
| `Domino Live.dll` | live sync |

The settings are in `DominoLink.ini` in `domino\IniFiles\<your Windows name>`. If something goes wrong, the log
`%TEMP%\DominoLink.log` helps.
