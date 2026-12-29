# Domino+

Write music in **Domino** and play it with the instruments of your music program.
With **FL Studio**, both run as one.

Built on [Domino](https://takabosoft.com/domino) by **Takabo Soft** and the partly finished
[Domino English Translation](https://github.com/Hans5958/Domino-English-Translation) by
**Hans5958** and contributors, completed here. Domino+ is unofficial and not connected to them.

![Domino+ with a song](images/domino.png)

**[Download Domino+](https://github.com/HatsuneMiku-39/domino-plus/releases/latest)** (Windows 10 or 11)

## Setup

1. Unpack the ZIP and open `domino\Domino.exe`.
2. Domino asks to load the Domino+ settings: click **Yes**.
3. Click **File → Preferences**.

   ![File, Preferences](images/menu-preferences.png)

4. Click **Domino+** at the end of the list. Under **loopMIDI**, click **Download** and install
   it. Then click **Set up**.

   ![The Domino+ page](images/preferences.png)

5. Right-click the loopMIDI icon next to the clock and tick **Autostart loopMIDI**.
   Without autostart, you have to start loopMIDI yourself every time, before Domino.
6. Restart Domino.

**Set up** should do all of loopMIDI for you. To check, open loopMIDI: the list should have the
ports `1` to `16` and `SysEx` (scroll down to see them all).

![loopMIDI with its ports](images/loopmidi.png)

### FL Studio

1. Close FL Studio and double-click `setup\fl-studio-setup.cmd`. It sets up everything in FL,
   including live sync. If Windows asks for permission, click **Yes**.
2. In FL, click **File → New from template → Domino → Domino A1-A16**. If FL is closed, you can also click
   **Domino+ → FL Studio → Launch Domino template → Domino Link A1-A16** in Domino.

   ![File, New from template, Domino](images/fl-template.png)

3. Drag an instrument onto channel **A01**. It plays Domino's track on port A, channel 1.
   **A02** plays channel 2, and so on.

   ![The channels in FL Studio](images/fl-channels.png)

In your own project, right-click a channel, click **Receive notes from** and pick the port and MIDI
channel. Its name doesn't matter. Domino tracks without an instrument stay silent: while Domino
plays and while you work in it, Domino Link selects the channel `catcher` (or none, if there is no
catcher), then yours again. To switch that off: **Domino+ → FL Studio → Select catcher …**.

On the right of Domino's menu bar you see which instrument plays the selected track, and which channel is
selected in FL. A new instrument shows up after its first notes. **[Select catcher]** next to it selects
the catcher in FL. To hide both: **Domino+ → FL Studio → Show
instrument and selected channel**.

FL Studio 21 only: in Domino, click **Domino+ → FL Studio → Recording offset → 50 ms**.

### Other music programs

1. In the MIDI settings, switch on the input **1**. That is Domino's port A (**2** is port B, …).
2. Make one instrument track per Domino channel, with that input and channel.

Only FL Studio is tested.

### Live sync (optional, FL Studio 2026 only)

What you write in Domino appears in FL Studio by itself. The FL Studio setup above installs it.

1. In Domino, click **Domino+ → FL Studio → Launch Domino template** and pick a **Domino Live** size. It opens a
   new FL project for your song.
2. Is FL already open? In FL, click **File → New from template → Domino → Domino Live A1-A16**. In
   Domino, click **Domino+ → FL Studio → Connect Domino Live**.

Next time, click **Domino+ → FL Studio → Open "your project.flp"**, or open it in FL and click
**Connect Domino Live** again.

Right of **Domino+** you now see a dot: green is connected, red is not in sync, grey is waiting for
FL. Click it to see why, to send everything again or to disconnect.

You can also have Domino inside FL Studio: in the mixer, click the track **Domino Live**, then
**Domino Live** on the right.

![Domino inside Domino Live](images/domino-live.png)

Notes you change in FL go back to Domino when you save. [More about live sync](live-sync/README.md)

### Domino as a plugin (optional)

1. In FL, click **Options → Manage plugins**, add the folder `vst-plugin` under
   **Plugin search paths** and click **Find installed plugins**.
2. Add **Domino Window** as an instrument.

## Using it

Start Domino, then your music program. loopMIDI has to be running: with autostart it is, otherwise
start it first.

- **Use your MIDI keyboard in Domino:** click **MIDI Controller** and pick it. **None** gives it
  back.

  ![The MIDI Controller menu](images/menu-midi-controller.png)

- **First note cut off:** raise **Domino+ → Pre-roll**.

  ![Domino+, Pre-roll](images/menu-pre-roll.png)

## Problems

- **No sound:** a red dot at the top of Domino says what is wrong with loopMIDI. No dot? Click
  **Domino+ → Settings → Check**.
- **FL's files are outdated:** **Domino+ → FL Studio** shows it at the bottom. Close FL, then click
  **Domino+ → Settings → Run setup**.
- **All tracks play on one instrument in FL:** set its **Receive notes from** to one MIDI channel.
- **No modulation or pitch bend in FL:** press Stop. FL's hint bar says if an instrument is missing, or
  if two always play together and one needs `A01` in front of its name.
- **loopMIDI or FL Studio isn't found:** click **Domino+ → Settings**. For loopMIDI, click
  **Set up** and choose `loopMIDI.exe`. For FL, choose `FL64.exe` at **Program**.
- **No Domino+ page:** `version.dll` and the folder `addons` must be next to `Domino.exe`.
- **Something else:** [open an issue](https://github.com/HatsuneMiku-39/domino-plus/issues).
