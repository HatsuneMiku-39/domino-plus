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
3. Click **Domino+ → Settings**. Under **loopMIDI**, click **Download** and install it. Then click
   **Set up**.

   ![The Domino+ page](images/preferences.png)

4. Right-click the loopMIDI icon next to the clock and tick **Autostart loopMIDI**.
   Without autostart, you have to start loopMIDI yourself every time, before Domino.
5. Restart Domino. The settings should now say **loopMIDI is running**.

### FL Studio

1. Close FL Studio. In Domino, click **Domino+ → Settings → Run setup**. If Windows asks for
   permission, click **Yes**.
2. Click **Domino+ → FL Studio → Launch Domino template → Domino Link A1-A16**. If FL is already
   open, take the template there:

   ![File, New from template, Domino](images/fl-template.png)

3. Drag an instrument onto channel **A01**. It plays Domino's track on port A, channel 1.
   **A02** plays channel 2, and so on.

   ![The channels in FL Studio](images/fl-channels.png)

In your own project, right-click a channel, click **Receive notes from** and pick the port and MIDI
channel. Its name doesn't matter.

FL Studio 21 only: click **Domino+ → FL Studio → Recording offset → 50 ms**.

### Live sync (optional, FL Studio 2026 only)

Your Domino notes appear in FL's patterns by themselves. Click **Domino+ → FL Studio → Launch Domino
template** and pick a **Domino Live** size. If FL is already open, take the template there and click
**Domino+ → FL Studio → Connect Domino Live**.

The dot next to **Domino+** is green when both are connected. If it's red, click it to see why.
Notes you change in FL go back to Domino when you save.

To have Domino inside FL, open **Domino Live** on the mixer track of the same name.
[More about live sync](live-sync/README.md)

### Other music programs

1. In the MIDI settings, switch on the input **1**. That is Domino's port A (**2** is port B, …).
2. Make one instrument track per Domino channel, with that input and channel.

Only FL Studio is tested.

## Using it

Start Domino, then your music program.

- **Dark mode:** click **Domino+ → Settings → Theme** and pick **Dark**, or click a color to make your
  own theme.

  ![Domino+ in dark mode](images/dark.png)

- **Everything is too small:** set **Size** to 200 % in **Domino+ → Settings** (experimental).
- **Play your MIDI keyboard in Domino:** pick it under **MIDI Controller**. **None** gives it back.
- **First note cut off:** raise **Domino+ → Pre-roll**.
- **Which instrument plays this track?** With FL Studio, the menu bar shows it, next to the
  channel that is selected in FL.

More in the [details](docs/details.md). How it works inside is in the [technical notes](docs/technical.md).

## Problems

- **No sound:** a red dot at the top of Domino says what is wrong with loopMIDI. No dot? Click
  **Domino+ → Settings → Check**.
- **All tracks play on one instrument in FL:** set its **Receive notes from** to one MIDI channel.
- **FL's files are outdated:** close FL and click **Domino+ → Settings → Run setup**.
- **loopMIDI or FL Studio isn't found:** in **Domino+ → Settings**, click **Set up** and choose
  `loopMIDI.exe`, or choose `FL64.exe` at **Program**.
- **No Domino+ menu:** `version.dll` and the folder `addons` must be next to `Domino.exe`.
- **Something else:** look at the known issues below, or [open an issue](https://github.com/HatsuneMiku-39/domino-plus/issues).

## Known issues

- **Size is experimental.** It only works well at 200 %. At 125, 150 and 175 %, icons are blurry and
  thin lines can look uneven.
- **Live sync is still new.** Use a copy of your song.
- **Playing from the middle of a long note:** the note stays silent. Domino only sends a note at its start.
- **Tempo changes in a song:** FL Studio follows them, but doesn't record them.
