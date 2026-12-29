# name=Domino Link
# supportedDevices=SysEx,Domino Link
# receiveFrom=Domino Link
# Domino Link for FL Studio
#
# Makes FL Studio follow the Domino MIDI editor, the way Cubase does:
#   * press Play in Domino  -> FL starts at the same song position
#   * move Domino's playhead while playing -> FL jumps along
#   * press Stop in Domino  -> FL stops
#   * press Play/Stop in FL -> Domino starts/stops too (needs Domino's MMC slave)
#   * move FL's playhead while playing -> Domino jumps along
#   * FL takes over Domino's tempo (needs Domino's "Broadcast timing clock" and the Domino Link add-on
#     version.dll next to Domino.exe, because FL 21.0 does not pass MIDI clock to scripts)
#   * without Domino, FL plays as if this script weren't there
#   * on Domino's instrument ports, controllers and pitch bend reach the FL instrument that plays the notes
#     of the same MIDI input (its port and MIDI channel), whatever it is called
#   * while Domino plays, the channel "catcher" is selected (or none, without a catcher), because FL plays notes that
#     no instrument is set to on the selected one. FL's hint bar names them after Stop
#   * Domino's menu bar shows which instrument plays the selected track, and which channel is selected in FL
# Because FL really runs its transport, FL can record what Domino plays.
#
# How it works: Domino sends MIDI Time Code (MTC) while it plays
# (Domino: Preferences > Sync > "Enable MTC Master"). This script reads that
# time code. Domino never sends Start/Stop/Song Position messages, so a stop
# is detected when the time code goes quiet.
#
# Setup (FL Studio: Options > MIDI settings):
#   Input  "SysEx" (the loopMIDI port Domino's MTC goes to):
#          Enable it, Controller type = "Domino Link (user)", Port = 17
#   Output "SysEx": Port = 17, "Send master sync" OFF
#   Inputs "1".."16" (Domino's ports A..P): Controller type = "Domino Link (user)", Port = 1..16
# See README.md for the setup.

import midi
import transport
import device
import ui
import general
import channels
import plugins
import mixer

try:
    import time
    _clock = time.perf_counter
except Exception:  # FL's embedded Python normally has time; fall back just in case
    _clock = None

# ---------------------------------------------------------------- settings --
STOP_TIMEOUT_MS = 200      # time code silent this long = Domino stopped
JUMP_THRESHOLD_MS = 120    # time code jumping more than this = playhead moved
START_OFFSET_MS = 0        # keeps FL this far ahead of Domino. FL 2026: 0, FL 21: about 50. Set it in Domino: Preferences >
                           # Synchronization > Recording offset. That value replaces this one
ALIGN_TO_DOMINO = True     # if Domino starts while FL already plays, nudge FL onto Domino's exact position
FORCE_SONG_MODE = True     # switch FL to Song mode when Domino starts it
DISABLE_COUNTDOWN = True   # turn off FL's record countdown (it would break sync)
CONTROL_DOMINO = True      # FL Play/Stop also starts/stops Domino via MMC
FOLLOW_FL_JUMPS = True     # moving FL's playhead while playing moves Domino too
FL_JUMP_THRESHOLD_MS = 250 # FL's position jumping more than this = playhead moved in FL
FOLLOW_TEMPO = True        # take over the tempo the Domino add-on reads from Domino's MIDI clock
FORWARD_CONTROLLERS = True # instrument ports: controllers/pitch bend go to the matching FL instrument
USE_CATCHER = True         # while Domino plays, select the catcher, so that notes without an instrument play on no other one.
                           # Domino > Domino+ > FL Studio replaces this value
MMC_DEVICE_ID = 0x7F       # 0x7F = all devices (Domino's default is 127)
MMC_FPS = 30               # frame rate used for MMC locate messages (Domino ignores sub-frames)
SHOW_HINTS = True          # status text in FL's hint bar

PASS_CC = (64, 120, 123)   # left to FL: sustain ("Foot pedal controls note off"), sound off, all notes off
DROP_CC = (0, 6, 32, 38, 96, 97, 98, 99, 100, 101)  # bank select and RPN/NRPN: never forwarded
CC_PARAM = 4096            # FL's VST wrapper exposes "MIDI CC #0..#127" as parameters 4096..4223
AFTERTOUCH_PARAM = 4224    # ... and "MIDI Channel 1 Aftertouch" as 4224

IDLE, FOLLOW, LEAD = 'idle', 'follow', 'lead'
LIVE_LEAD_MS = 80            # live sync: Domino needs about this long to start or jump when FL asks for it


def timecode_to_ms(hours, minutes, seconds, frames, rate):
    """MTC rate code: 0=24, 1=25, 2=29.97 drop-frame, 3=30 fps."""
    if rate == 2:
        total_minutes = 60 * hours + minutes
        frame_no = (108000 * hours + 1800 * minutes + 30 * seconds + frames
                    - 2 * (total_minutes - total_minutes // 10))
        return frame_no * 1000.0 / 29.97
    fps = (24, 25, 30, 30)[rate]
    return ((hours * 60 + minutes) * 60 + seconds) * 1000.0 + frames * 1000.0 / fps


class MtcReader:
    """Collects the 8 quarter-frame pieces and returns the position in ms."""

    FPS = (24.0, 25.0, 29.97, 30.0)

    def __init__(self):
        self.reset()

    def reset(self):
        self.pieces = [0] * 8
        self.mask = 0
        self.last_piece = -1

    def feed(self, data1):
        piece = (data1 >> 4) & 7
        if piece == 0:
            self.mask = 0
        elif piece != self.last_piece + 1:
            # out of order (Domino always starts a run at piece 0); wait for the next run
            self.mask = 0
            self.last_piece = piece
            return None
        self.pieces[piece] = data1 & 0x0F
        self.mask |= 1 << piece
        self.last_piece = piece
        if piece != 7 or self.mask != 0xFF:
            return None
        self.mask = 0
        p = self.pieces
        rate = (p[7] >> 1) & 3
        ms = timecode_to_ms(p[6] | ((p[7] & 1) << 4), p[4] | (p[5] << 4),
                            p[2] | (p[3] << 4), p[0] | (p[1] << 4), rate)
        # piece 7 arrives 7 quarter-frames after the frame it describes
        return ms + 7 * 1000.0 / (4 * self.FPS[rate])


def set_fl_tempo(tempo):
    """1000 = 1 BPM, like mixer.getCurrentTempo()"""
    general.processRECEvent(midi.REC_Tempo, tempo, midi.REC_UpdateValue | midi.REC_UpdateControl)


def fl_bpm():
    return mixer.getCurrentTempo() / 1000.0


class Link:
    def __init__(self, clock):
        self.clock = clock
        self.mtc = MtcReader()
        self.state = IDLE
        self.last_seen = None        # wall time of the last time code / clock byte
        self.last_pos = None         # last Domino position (ms) and when it arrived
        self.last_pos_time = None
        self.fl_playing = False
        self.expected_playing = None  # FL play state we caused ourselves
        self.wait_for_silence = False # ignore Domino until its time code stops
        self.align_pending = False
        self.fl_ref = None           # FL position (ms) and when it was read, to notice jumps made in FL
        self.ignore_fl_until = 0.0   # FL position changes before this time are our own
        self.tempo_seen = mixer.getCurrentTempo()
        self.started_at = None       # when the current play started (FL's tempo may still be catching up)
        self.live = False            # live sync: the Domino Live plugin starts, moves and stops FL with Domino
        self.changed_at = None       # live sync: FL was started or stopped, by whom is not clear yet
        self.moved_at = None         # live sync: FL jumped, together with Domino or not
        self.next_tempo = None       # Domino's tempo while it is stopped, and when the add-on last said so
        self.next_tempo_time = None
        self.lead_sent = None        # where FL started Domino (ms) and when
        # SysEx messages are only noted when they come in, and on_idle does the rest. FL calls OnMidiIn on its MIDI
        # thread, and most FL functions wait there for FL's window thread. That one gives each SysEx buffer back to
        # Windows, which waits for the MIDI thread: with two SysEx messages in a row, FL froze for good.
        self.due_tempo = None
        self.due_offset = None
        self.due_pos = None
        self.asked = None            # Domino's menu bar: (port, MIDI channel) of the selected track, 0 = the conductor
        self.asked_at = -10.0
        self.answer_now = False
        self.due_catcher = False
        self.players = {}            # port -> (when, for each MIDI channel the FL channels), from the other copies
        self.answered = None
        self.answered_at = -10.0

    # ---------------------------------------------------------- helpers --
    def hint(self, text):
        if SHOW_HINTS:
            try:
                ui.setHintMsg('Domino Link: ' + text)
            except Exception:
                pass

    # FL's own ms position ignores tempo changes made by scripts, so positions go through ticks and the
    # current tempo (the same as Domino's once the tempo is synced; one tempo for the whole song)
    def fl_ms(self):
        return transport.getSongPos(midi.SONGLENGTH_ABSTICKS) * 60000.0 / (general.getRecPPQ() * fl_bpm())

    def set_fl_pos(self, ms):
        ticks = (ms + START_OFFSET_MS) * fl_bpm() * general.getRecPPQ() / 60000.0
        transport.setSongPos(max(0, int(round(ticks))), midi.SONGLENGTH_ABSTICKS)
        self.fl_ref = None
        self.ignore_fl_until = self.clock() + 0.1

    def start_fl(self, pos_ms):
        if FORCE_SONG_MODE and transport.getLoopMode() == 0:
            transport.setLoopMode()
        if DISABLE_COUNTDOWN and transport.isRecording():
            try:
                if ui.isPrecountEnabled():
                    transport.globalTransport(midi.FPT_CountDown, 1)
            except Exception:
                pass
        self.set_fl_pos(pos_ms)
        if not transport.isPlaying():
            self.expected_playing = True
            transport.start()
        self.fl_playing = True
        self.started_at = self.clock()
        self.hint('following Domino from %s' % fmt_ms(pos_ms))

    def stop_fl(self):
        if transport.isPlaying():
            self.expected_playing = False
            transport.stop()
        self.fl_playing = False

    def send_mmc(self, *data):
        if not CONTROL_DOMINO:
            return
        try:
            if device.isAssigned():
                device.midiOutSysex(bytes([0xF0, 0x7F, MMC_DEVICE_ID, 0x06] + list(data) + [0xF7]))
        except Exception:
            pass

    def mmc_locate(self, ms):
        """Point Domino at ms; returns the time actually sent (whole frames: Domino ignores sub-frames)."""
        frames = int(round(max(0.0, ms) * MMC_FPS / 1000.0))
        fr = frames % MMC_FPS
        secs = frames // MMC_FPS
        hr, mn, sc = secs // 3600, (secs // 60) % 60, secs % 60
        rate_bits = {24: 0, 25: 1, 30: 3}.get(MMC_FPS, 3) << 5
        self.send_mmc(0x44, 0x06, 0x01, (hr & 0x1F) | rate_bits, mn, sc, fr, 0)
        return frames * 1000.0 / MMC_FPS

    def set_next_tempo(self, tempo):
        """The tempo at Domino's playhead while Domino is stopped (1000 = 1 BPM)."""
        self.next_tempo = tempo
        self.next_tempo_time = self.clock()

    def take_next_tempo(self):
        """Play was pressed in FL: take Domino's tempo. False: Domino didn't say it just now, maybe it isn't there."""
        if self.next_tempo is None or self.clock() - self.next_tempo_time > 5.0:
            return False
        if FOLLOW_TEMPO and self.next_tempo != mixer.getCurrentTempo():
            set_fl_tempo(self.next_tempo)
            self.tempo_seen = mixer.getCurrentTempo()
        return True

    def lead_domino(self):
        """Play was pressed in FL. If Domino is there, FL takes its tempo and lines up before Domino starts,
        because a jump later would cut Domino's first note."""
        if not self.take_next_tempo():
            self.mmc_locate(self.fl_ms() - START_OFFSET_MS)
        else:
            pos = self.fl_ms() - START_OFFSET_MS
            # the whole frame before it, so that a note right there isn't skipped
            pos = int(max(0.0, pos) * MMC_FPS / 1000.0 + 0.01) * 1000.0 / MMC_FPS
            self.set_fl_pos(pos)
            self.mmc_locate(pos)
            self.lead_sent = (pos, self.clock())
        self.send_mmc(0x02)

    def set_offset(self, ms):
        """The recording offset from Domino's Preferences."""
        global START_OFFSET_MS
        if ms == START_OFFSET_MS:
            return
        START_OFFSET_MS = ms
        if self.state != IDLE:
            self.align_pending = True    # already playing: line FL up again with the new value
        self.hint('recording offset %d ms' % ms)

    def set_live(self, on):
        if on == self.live:
            return
        self.live = on
        self.align_pending = False
        self.changed_at = self.moved_at = None
        self.fl_ref = None

    def forget_position(self):
        self.mtc.reset()
        self.last_pos = None
        self.last_pos_time = None

    # ------------------------------------------------------ MIDI input --
    def on_quarter_frame(self, data1):
        now = self.clock()
        self.last_seen = now
        pos = self.mtc.feed(data1)
        if pos is None or self.wait_for_silence:
            return
        if self.live:
            if self.state == IDLE:
                self.state = FOLLOW
            self.remember(pos, now)
            return
        if self.state == IDLE:
            if transport.isPlaying():
                # FL was already running (started by hand) - treat FL as the leader
                self.state = LEAD
                self.align_pending = ALIGN_TO_DOMINO
            elif self.due_tempo is not None:
                return    # FL needs the tempo first (on_idle), so start with the next position
            else:
                self.state = FOLLOW
                self.start_fl(pos)
                self.remember(pos, now)
                return
        if self.align_pending:
            self.align_pending = False
            sent, self.lead_sent = self.lead_sent, None
            if sent is not None and abs(pos - sent[0] - (now - sent[1]) * 1000.0) < 60:
                pass    # FL is lined up already and Domino started right away
            elif abs(self.fl_ms() - (pos + START_OFFSET_MS)) > 15:
                self.set_fl_pos(pos)
        elif self.last_pos is not None:
            expected = self.last_pos + (now - self.last_pos_time) * 1000.0
            if abs(pos - expected) > JUMP_THRESHOLD_MS:
                self.set_fl_pos(pos)
                self.hint('jumped to %s' % fmt_ms(pos))
        self.remember(pos, now)

    def remember(self, pos, now):
        self.last_pos = pos
        self.last_pos_time = now

    def on_clock(self):
        self.last_seen = self.clock()

    def on_full_frame(self, sysex):
        # F0 7F <dev> 01 01 hr mn sc fr F7 - only used to follow jumps while playing
        if len(sysex) < 10 or self.state == IDLE or self.wait_for_silence or self.live:
            return
        hr = sysex[5]
        pos = timecode_to_ms(hr & 0x1F, sysex[6], sysex[7], sysex[8], (hr >> 5) & 3)
        now = self.clock()
        self.due_pos = (pos, now)
        self.remember(pos, now)

    # ----------------------------------------------------------- polling --
    # ----------------------------------------------- Domino's menu bar --
    def on_question(self, port, channel, what):
        """F0 7D 17 port channel n F7 from the add-on every 2 seconds: the selected track. n: 1 = tell what plays it and which
        channel is selected in FL, 2 = select the catcher."""
        self.asked = (port, channel) if what & 1 else None
        self.asked_at = self.clock()
        self.answer_now = True
        self.due_catcher = self.due_catcher or what & 2 != 0

    def on_players(self, sysex):
        """F0 7D 18 from the copy of this script on a note port (PortRouter.report)."""
        playing, at = [], 4
        while len(playing) < 16 and at < len(sysex) - 1:
            n = sysex[at]
            at += 1
            if n in (0, 0x7F):
                playing.append(None if n == 0 else ())
                continue
            playing.append(tuple(sysex[at + 2 * k] << 7 | sysex[at + 2 * k + 1] for k in range(n)))
            at += 2 * n
        if len(playing) == 16:
            self.players[sysex[3]] = (self.clock(), playing)

    def answer(self, now):
        """F0 7D 15 port channel state copies, what plays the track, 0, the selected channel F7. State: 0 = not known yet,
        1 = known, 2 = no instrument, 3 = the port's copy of this script isn't there."""
        port, channel = self.asked
        state, name = 0, ''
        if port:
            when, playing = self.players.get(port, (-100.0, ()))
            if now - when > 10.0:
                state = 3
            else:
                playing = playing[channel - 1]
                state = 0 if playing is None else 1 if playing else 2
                name = ' + '.join(anywhere(channels.getChannelName, i) for i in playing or ())
        try:
            i, more = channels.selectedChannel(1, 0, 1), channels.selectedChannel(1, 1, 1)
        except TypeError:
            i, more = channels.selectedChannel(), -1
        selected = '' if i < 0 else anywhere(channels.getChannelName, i)
        try:
            copies = min(127, device.dispatchReceiverCount())
        except Exception:
            copies = 0
        said = [port, channel, state, copies] + spell(name) + [0] + spell(selected)
        if i >= 0 and more >= 0 and more != i:
            said += [ord(k) for k in ' + others']
        if self.answer_now or said != self.answered:
            self.answered, self.answer_now = said, False
            if device.isAssigned():
                device.midiOutSysex(bytes([0xF0, 0x7D, 0x15] + said + [0xF7]))

    def select_catcher(self):
        try:
            count = channels.channelCount(True)
        except TypeError:
            count = channels.channelCount()
        catcher = None
        for i in range(count):
            if anywhere(channels.getChannelName, i).lower().startswith('catcher') and anywhere(channels.getChannelMidiInPort, i) == -2:
                catcher = i
                break
        for i in range(count):
            if i != catcher and anywhere(channels.isChannelSelected, i):
                anywhere(channels.selectChannel, i, 0)
        if catcher is not None:
            anywhere(channels.selectChannel, catcher, 1)
        device.dispatch(-1, 0xF4, bytes([0xF0, 0x7D, 0x19, 0xF7]))

    def menu_bar(self, now):
        if self.due_catcher:
            self.due_catcher = False
            self.select_catcher()
        if self.asked and now - self.asked_at < 6.0 and (self.answer_now or not 0 <= now - self.answered_at < 0.15):
            self.answered_at = now
            self.answer(now)

    def on_idle(self):
        now = self.clock()
        try:
            self.menu_bar(now)
        except Exception:
            pass                                             # a channel was just removed
        if self.due_offset is not None:
            offset, self.due_offset = self.due_offset, None
            self.set_offset(offset)
        if self.due_tempo is not None:
            set_fl_tempo(self.due_tempo)
            self.due_tempo = None
        if self.due_pos is not None:
            (pos, since), self.due_pos = self.due_pos, None
            if self.state != IDLE:
                self.set_fl_pos(pos + (now - since) * 1000.0)
        playing = transport.isPlaying()

        tempo = mixer.getCurrentTempo()
        if tempo != self.tempo_seen:
            # positions in ms are computed with the new tempo now: not a jump made in FL
            self.tempo_seen = tempo
            self.fl_ref = None
            self.ignore_fl_until = now + 0.15
            if self.state != IDLE and self.started_at is not None and now - self.started_at < 2.0:
                # FL only just took over Domino's tempo: place it again with that tempo, once per start
                self.started_at = None
                self.align_pending = True

        if self.last_seen is not None and (now - self.last_seen) * 1000.0 > STOP_TIMEOUT_MS:
            # Domino's time code went quiet: Domino stopped
            self.last_seen = None
            self.forget_position()
            if self.wait_for_silence:
                self.wait_for_silence = False
            elif self.state in (FOLLOW, LEAD):
                self.state = IDLE
                if playing:
                    self.stop_fl()
                    playing = False
                self.hint('Domino stopped')

        if self.live:
            self.live_idle(now, playing)
            return

        if playing != self.fl_playing:
            if self.expected_playing is not None and playing == self.expected_playing:
                pass  # our own start/stop
            elif playing:
                # Play pressed in FL: let Domino follow from FL's position. Without Domino, FL plays
                # exactly as it would without this script.
                self.state = LEAD
                self.align_pending = True
                self.forget_position()
                self.lead_sent = None
                self.lead_domino()
                self.started_at = now
            else:
                # Stop pressed in FL
                if self.state != IDLE:
                    self.send_mmc(0x01)
                    self.wait_for_silence = self.last_seen is not None
                self.state = IDLE
                self.forget_position()
            self.expected_playing = None
            self.fl_playing = playing
            self.fl_ref = None

        if FOLLOW_FL_JUMPS and playing and self.state in (FOLLOW, LEAD) and not self.wait_for_silence:
            pos = self.fl_ms()
            if self.fl_ref is not None and now > self.ignore_fl_until:
                expected = self.fl_ref[0] + (now - self.fl_ref[1]) * 1000.0
                if abs(pos - expected) > FL_JUMP_THRESHOLD_MS:
                    # the playhead was moved in FL: take Domino along (FL is lined up once Domino answers)
                    sent = self.mmc_locate(pos - START_OFFSET_MS)
                    self.forget_position()
                    self.align_pending = True
                    self.fl_ref = None
                    self.ignore_fl_until = now + 0.1
                    self.hint('Domino jumped to %s' % fmt_ms(sent))
                    return
            self.fl_ref = (pos, now)


    def live_idle(self, now, playing):
        """Live sync: the plugin moves FL. Only what you do in FL itself goes to Domino from here."""
        if playing != self.fl_playing:
            if self.changed_at is None:
                self.changed_at = now
            if now - self.changed_at < 0.03:
                return                   # Domino's time code tells in a moment who did it
            self.changed_at = None
            domino = self.last_seen is not None and now - self.last_seen < 0.025
            if playing and not domino:   # Play pressed in FL: Domino joins a little further on, it needs a moment
                self.state = LEAD
                self.forget_position()
                self.take_next_tempo()
                pos = self.fl_ms()
                self.mmc_locate(pos + LIVE_LEAD_MS if pos > 250 else 0.0)
                self.send_mmc(0x02)
            elif playing:
                self.state = FOLLOW
            else:
                if domino:               # Stop pressed in FL
                    self.send_mmc(0x01)
                    self.wait_for_silence = True
                self.state = IDLE
                self.forget_position()
            self.fl_playing = playing
            self.expected_playing = None
            self.fl_ref = None
            self.moved_at = None
            return
        self.changed_at = None
        if not (FOLLOW_FL_JUMPS and playing and self.state != IDLE) or self.wait_for_silence:
            return
        pos = self.fl_ms()
        if self.fl_ref is not None and now > self.ignore_fl_until:
            if abs(pos - self.fl_ref[0] - (now - self.fl_ref[1]) * 1000.0) > FL_JUMP_THRESHOLD_MS:
                self.moved_at = now
        self.fl_ref = (pos, now)
        if self.moved_at is not None and now - self.moved_at > 0.2:
            self.moved_at = None
            if self.last_pos is not None and abs(pos - self.last_pos - (now - self.last_pos_time) * 1000.0) > 250:
                sent = self.mmc_locate(pos + LIVE_LEAD_MS)   # the playhead was moved in FL
                self.forget_position()
                self.hint('Domino jumped to %s' % fmt_ms(sent))


def anywhere(function, index, *more):
    """Calls an FL function with an index that counts all channels, not only the shown group (newer FL versions)."""
    try:
        return function(index, *(more + (True,)))
    except TypeError:
        return function(index, *more)


class PortRouter:
    """An instrument port (Domino port A..P = FL port 1..16): send controllers to the right instrument.
    Notes are left to FL, which routes them with the channels' "Receive notes from" locks. FL has no such lock for
    controllers, and tells a script an instrument's port but not its MIDI channel. So this looks which instruments of
    the port start to sound with the notes of which MIDI channel. Until that is known, controllers wait. A name like
    "A01" helps before the first note, or when two instruments always play together.
    An instrument's activity is 0 = silent, 0.5 = a note is held, and 1 for a moment when a note starts.

    FL plays notes that no channel is set to on the selected channel, even if that one is set to another MIDI channel.
    So the catcher, an empty channel, is selected instead while notes come in. Without a catcher, a selected channel
    that has a MIDI input is deselected: with nothing selected FL drops these notes. After Stop the user's channels are
    selected again. What they click during playback stays selected, unless FL records. While the user works in Domino,
    the catcher stays selected all the time: then it already is when the first note comes."""

    START = 0.06                 # an instrument sounds this long after its note came in, at the latest (s)
    PAUSE = 0.004                # not looked at again sooner, for songs with a flood of notes
    MISSES = 3                   # an instrument that was found is only given up after this many notes without it
    SOUNDS = (0.02, 0.06, 0.11)  # silent between the first two and again between the last two (s): not heard at all.
                                 # Once isn't enough: a short drum is over soon, and a large audio buffer answers late

    def __init__(self, port, clock):
        self.port = port
        self.clock = clock
        self.built = -10.0
        self.known = []              # the channels as they were at the last look
        self.fresh = None            # what rebuild found, for the MIDI thread
        self.inputs = ()             # the FL channels that listen to this port
        self.named = {}              # MIDI channel 1..16 -> FL channel index, by name
        self.waiting = {}            # hints: MIDI channel -> since when its controllers reach nothing
        self.hint_at = 0.0
        self.hint = ''               # shown last. FL clears it when it stops, so it is shown again then
        self.last = {}               # MIDI channel -> its last controllers, for an instrument that is found later
        self.aside = []              # the user's channels, to be selected again after Stop
        self.instead = None          # what is selected meanwhile. None = nothing played since Stop
        self.theirs = False          # the user has selected something else during playback
        self.caught = (-1.0, False)  # when that was looked at last, and what catch() returned
        self.catching = USE_CATCHER
        self.stay = False            # the user works in Domino
        self.began = -10.0           # when Domino's playback started last
        self.peeks = []              # (time, levels) seen by OnIdle, for the MIDI thread
        self.alone = set()           # hints: MIDI channels that played and may have no instrument
        self.shared = False          # they are heard on a selected channel without a MIDI input
        self.told = None             # for Domino's menu bar: what the copy on the sync port was told last, and when
        self.told_at = -10.0
        self.looked_up = -10.0
        self.due = []                # SysEx messages, only noted when they come in (see Link)
        self.sysex_at = -10.0
        self.later = []              # controllers that came right after one
        self.none = set()            # MIDI channels without an instrument
        self.forget()

    def forget(self):
        self.found = {}              # MIDI channel -> the FL channels that play it
        self.not_it = set()          # (MIDI channel, FL channel) that don't belong together
        self.misses = {}             # (MIDI channel, FL channel) -> notes without a sound
        self.clues = {}              # FL channel -> sets of MIDI channels, one of each set started it
        self.starts = []             # (time, MIDI channel) of the latest notes
        self.held = {}               # (MIDI channel, key) -> [since when, the FL channels that were silent, looked at]
        self.latest = {}             # MIDI channel -> when its latest note started
        self.lasts = {}              # FL channel -> how long it was heard after a note: a drum may end by itself
        self.played = {}             # MIDI channel -> how many notes were looked at
        self.levels = {}
        self.looked = 0.0
        self.sure = {}               # MIDI channel -> notes of it alone that started an instrument
        self.quiet = {}              # (MIDI channel, FL channel) -> held notes during which it was silent
        self.none = set()
        self.slow = False            # instruments answer too late to tell

    # ------------------------------------------------- FL's channels --
    def rebuild(self):
        try:
            count = channels.channelCount(True)
        except TypeError:
            count = channels.channelCount()
        inputs, named, known = [], {}, []
        for i in range(count):
            name = anywhere(channels.getChannelName, i)
            port = anywhere(channels.getChannelMidiInPort, i)
            known.append((name, port))
            if port == self.port:
                inputs.append(i)
            elif port > 0:
                continue             # listens to another port, whatever its name says
            s = slot_of(mixer.getTrackName(anywhere(channels.getTargetFxTrack, i))) or slot_of(name)
            if s and s[0] == self.port and s[1] not in named:
                named[s[1]] = i
        self.fresh = (known, tuple(inputs), named)
        self.built = self.clock()

    def refresh(self):
        fresh, self.fresh = self.fresh, None
        if fresh:
            known, self.inputs, self.named = fresh
            old, self.known = self.known, known
            if self.moved(known, old):           # channels were added, removed, moved or given another input: start over
                self.forget()
                self.aside, self.instead, self.theirs = [], None, False

    def moved(self, known, old):
        renamed = [port for _, port in known] == [port for _, port in old] and sorted(known) != sorted(old)
        return known != old and not renamed

    def selected(self):
        try:
            i = channels.selectedChannel(1, 0, 1)
        except TypeError:
            i = channels.selectedChannel()
        return i if i >= 0 and anywhere(channels.getChannelMidiInPort, i) == -2 else None

    def targets(self, midi_channel):
        found = self.found.get(midi_channel)
        if found:
            return found
        i = self.named.get(midi_channel)
        return () if i is None or (midi_channel, i) in self.not_it else (i,)

    # -------------------------------------- which one plays what --
    def look(self, now):
        """Before each MIDI message of this port."""
        peeks, self.peeks = self.peeks, []
        if not self.inputs:
            return
        for when, seen in peeks:
            if when - self.looked >= self.PAUSE and len(seen) == len(self.inputs):
                self.sample(when, seen)
        if now - self.looked >= self.PAUSE:
            self.sample(now, [anywhere(channels.getActivityLevel, i) for i in self.inputs])

    def sample(self, now, seen):
        since = self.looked - self.START
        self.starts = [s for s in self.starts if s[0] > since]
        levels = {}
        for i, level in zip(self.inputs, seen):
            levels[i] = level
            if level <= 0:
                continue
            old = self.levels.get(i, 0.0)
            if old == 0 or level > 0.9 > old:            # it has just started a note
                first = max(since, now - self.START) if level > 0.9 else since
                by = frozenset(c for when, c, clean in self.starts if when > first)
                if by and any(clean for when, c, clean in self.starts if when > first):
                    if len(by) == 1:
                        c = min(by)
                        self.sure[c] = self.sure.get(c, 0) + 1
                    if not any(i in self.found.get(c, ()) for c in by) or len(by) == 1:
                        for c in by:
                            self.quiet.pop((c, i), None)
                elif not by and now - max(list(self.latest.values()) or [0.0]) < 0.3:
                    self.slow = True
                if by:
                    self.clues[i] = self.clues.get(i, [])[-30:] + [by]
                    if len(by) == 1:
                        self.not_it.discard((min(by), i))
                    self.think(i)
            latest = max([when for c, when in self.latest.items() if (c, i) not in self.not_it] or [now])
            self.lasts[i] = max(self.lasts.get(i, 0.0), now - latest)
        self.levels = levels
        self.looked = now
        for (c, key), note in list(self.held.items()):
            age = now - note[0]
            if note[3] and self.SOUNDS[0] <= age <= self.SOUNDS[2]:
                self.silent(c, note, levels, age > self.SOUNDS[1])
            if age < self.START:
                continue
            for i in self.inputs:
                if levels[i] <= 0 and i not in note[1] and age <= self.lasts.get(i, 0.0):
                    note[1].add(i)
                    self.missed(c, i)
            if not note[2]:
                note[2] = True
                self.played[c] = self.played.get(c, 0) + 1
                for i in self.targets(c):
                    if levels.get(i, 0) > 0:
                        self.misses.pop((c, i), None)
        self.leftover()

    def silent(self, c, note, levels, again):
        """A note of c is held long enough to be heard, and only instruments that are set to it could play it."""
        if not again:
            note[4].update(i for i in self.inputs if levels[i] <= 0)
        for i in self.inputs:
            if levels[i] > 0:
                note[4].discard(i)
            elif again and i in note[4]:
                note[4].discard(i)
                self.quiet[c, i] = self.quiet.get((c, i), 0) + 1
                if self.sure.get(c) and self.quiet[c, i] >= 2 and i in self.found.get(c, ()):
                    self.sure.pop(c)             # its MIDI input was changed
                    self.not_it.add((c, i))
                    self.found[c] = tuple(k for k in self.found[c] if k != i)
                    self.clues.pop(i, None)

    def nobody(self, c, notes):
        """No instrument plays c. One that was never heard, like an empty Sampler, could be the one: then it isn't known."""
        return not self.slow and not self.sure.get(c) and all(
            i in self.lasts and self.quiet.get((c, i), 0) >= notes for i in self.inputs)

    def chosen(self):
        return [i for i in range(len(self.known)) if anywhere(channels.isChannelSelected, i)]

    def catch(self, now):
        """Before FL gets a note. Returns whether only instruments that are set to it can play it."""
        if 0 <= now - self.caught[0] < 0.005:                # the other notes of a chord
            return self.caught[1]
        chosen = self.chosen()
        if self.instead is not None and chosen != self.instead and (self.aside or transport.isPlaying()):
            self.aside, self.theirs = [], True
        locked = [i for i in chosen if anywhere(channels.getChannelMidiInPort, i) != -2]
        catcher = [i for i in range(len(self.known)) if self.is_catcher(i)][:1]
        away = [i for i in chosen if i not in catcher] if catcher else locked
        if self.catching and away and (self.stay or not self.theirs or transport.isRecording()):
            for i in away:
                anywhere(channels.selectChannel, i, 0)
            for i in catcher:
                anywhere(channels.selectChannel, i, 1)
            self.aside = chosen
            chosen = self.chosen()
            locked = [i for i in locked if i in chosen]
        self.instead = chosen
        self.shared = any(i not in locked and not self.is_catcher(i) for i in chosen)
        self.caught = (now, not locked)
        return not locked

    def begin(self, now):
        """Domino starts to play, by itself or because FL has started. Its first note may come later."""
        self.began = now
        if self.chosen() != self.instead:
            self.aside, self.instead = [], None
        self.theirs = False
        self.caught = (-1.0, False)
        if self.catching:
            self.catch(now)

    def settings(self):
        """Does what the SysEx messages said. Not while they come in: FL could freeze (see Link)."""
        while self.due:
            n = self.due.pop(0)
            try:
                if n is None:                                # the user has selected the catcher: it stays
                    self.aside, self.instead = [], None
                    continue
                self.set_catching(n & 5 != 0)
                self.hold(n & 4 != 0)
                if n & 2:
                    self.begin(self.clock())
            except Exception:
                self.built = -10.0                           # a channel is gone

    def hold(self, on):
        """The user works in Domino, or no longer: then on_idle selects their channels again."""
        self.stay = on
        if on:                           # also if it stays: a click on some of FL's windows doesn't leave Domino
            self.theirs = False
            self.caught = (-1.0, False)
            self.catch(self.clock())

    def set_catching(self, on):
        """The setting in Domino's menu."""
        if on == self.catching:
            return
        self.catching = on
        self.caught = (-1.0, False)
        if not on:
            self.back()

    def is_catcher(self, i):
        return self.known[i][0].lower().startswith('catcher') and self.known[i][1] == -2

    def back(self):
        """Playback is over: selects the user's channels again, unless they have selected something else."""
        aside, instead = self.aside, self.instead
        self.aside, self.instead, self.theirs = [], None, False
        if aside and self.chosen() == instead:
            for i in instead:
                if i not in aside:
                    anywhere(channels.selectChannel, i, 0)
            for i in aside:
                anywhere(channels.selectChannel, i, 1)

    def missed(self, c, i):
        """A note of c is held and i, which can hold notes that long, is silent."""
        n = self.misses[c, i] = self.misses.get((c, i), 0) + 1
        mine = i in self.targets(c)
        if (c, i) in self.not_it or n < (self.MISSES if mine else 2):
            return
        self.not_it.add((c, i))
        if mine:                         # its MIDI input was changed, or its name is wrong
            self.found[c] = tuple(k for k in self.found.get(c, ()) if k != i)
            self.clues.pop(i, None)
            if self.last.get(c) and not self.targets(c):
                self.waiting.setdefault(c, self.clock())
        else:
            self.think(i)

    def think(self, i):
        clues = self.clues.get(i, ())
        for by in clues:
            left = [c for c in by if (c, i) not in self.not_it]
            if len(left) == 1:
                self.belongs(left[0], i)
        if len(clues) >= 6 and not any(i in found for found in self.found.values()):
            left = frozenset.intersection(*clues[-12:])                       # there at every start
            left = [c for c in left if (c, i) not in self.not_it]
            free = [c for c in left if not self.found.get(c)]
            if len(left) == 1 or len(free) == 1 and len(clues) >= 12:
                self.belongs((left if len(left) == 1 else free)[0], i)

    def leftover(self):
        """A MIDI channel that has only one instrument left."""
        taken = None
        for c, played in self.played.items():
            if played >= 6 and not self.found.get(c):
                if taken is None:
                    taken = set(i for found in self.found.values() for i in found)
                left = [i for i in self.lasts if (c, i) not in self.not_it]
                if played < 40 or any((c, i) in self.misses for i in left):   # later also one that plays them all
                    left = [i for i in left if i not in taken]
                if len(left) == 1:
                    self.belongs(c, left[0])
                    return

    def belongs(self, c, i):
        found = self.found.get(c, ())
        if i in found:
            return
        had = self.targets(c)
        self.found[c] = found + (i,)
        self.misses.pop((c, i), None)
        self.waiting.pop(c, None)
        if i not in had:
            for kind, data1, data2 in list(self.last.get(c, {}).values()):
                self.send(i, kind, data1, data2)

    # ---------------------------------------------------- FL's window --
    def on_idle(self):
        now = self.clock()
        self.settings()
        self.catch_up()
        if self.stay and self.aside:
            try:
                if self.chosen() != self.instead:            # clicked in FL: that channel comes back later
                    self.aside, self.instead = [], None
            except Exception:
                self.built = -10.0
        if self.instead is not None and not self.stay and not transport.isPlaying() \
                and now - max([self.began] + list(self.latest.values())) > 1.0:
            try:
                self.back()
            except Exception:
                self.built = -10.0                           # a channel is gone
        if now - self.built > 2.0:
            self.rebuild()
        inputs = self.inputs
        if inputs and self.held and len(self.peeks) < 50:
            try:
                self.peeks.append((now, [anywhere(channels.getActivityLevel, i) for i in inputs]))
            except Exception:
                pass                                         # a channel was just removed
        if SHOW_HINTS:
            self.tell(now)
        if not 0 <= now - self.looked_up < 0.3:
            self.looked_up = now
            try:
                self.report(now)
            except Exception:
                pass

    # ------------------------------------------- for Domino's menu bar --
    def report(self, now):
        """F0 7D 18 port, then for MIDI channels 1..16: how many FL channels play it (0 = not known yet, 7F = none), and
        which ones (2 x 7 bit). For the copy of this script on the sync port, which can reach Domino."""
        data = [0xF0, 0x7D, 0x18, self.port]
        for playing in self.instruments():
            if not playing:
                data.append(0 if playing is None else 0x7F)
                continue
            data.append(len(playing[:3]))
            for i in playing[:3]:
                data += [i >> 7 & 127, i & 127]
        data = bytes(data + [0xF7])
        if data != self.told or not 0 <= now - self.told_at < 3.0:
            self.told, self.told_at = data, now
            device.dispatch(-1, 0xF4, data)

    def instruments(self):
        """The FL channels that play MIDI channels 1..16, () = none, None = not known. Only looks: the MIDI thread may be
        changing it."""
        fresh, old = self.fresh, self.known
        known, inputs, named = fresh or (old, self.inputs, self.named)
        same = not self.moved(known, old)
        alone = all(port == -2 or port > 0 for _, port in known)
        playing = []
        for c in range(1, 17):
            found = self.found.get(c, ()) if same else ()
            if not found and c in named and not (same and (c, named[c]) in self.not_it):
                found = (named[c],)
            if found:
                self.none.discard(c)
            elif not inputs and alone:                       # nothing is set to this port
                pass
            else:
                if same and c in self.latest and self.nobody(c, 2):
                    self.none.add(c)
                ruled_out = self.played.get(c, 0) >= 4 and all(i in self.lasts and (c, i) in self.not_it for i in inputs)
                if not (same and (c in self.none or ruled_out)):
                    found = None
            playing.append(found)
        return playing

    def tell(self, now):
        """What reaches nothing, in FL's hint bar. FL shows every note there, so only once the notes have stopped."""
        if now - max(list(self.latest.values()) or [0.0]) < 0.5:
            self.hint = ''
            return
        if now < self.hint_at:
            try:
                if self.hint and not ui.getHintMsg():
                    ui.setHintMsg(self.hint)
            except Exception:
                pass
            return
        self.hint = ''
        none, unclear = [], []
        alone = [c for c in sorted(self.alone) if self.nobody(c, 2)]
        self.alone.clear()
        if len(alone) > 1 or not self.shared:                # one part alone on a channel for everything is fine
            none = ['%s%02d (MIDI input port %d, channel %d)' % (chr(64 + self.port), c, self.port, c) for c in alone]
            for c in alone:
                self.waiting.pop(c, None)
        for c, since in sorted(self.waiting.items()):
            played = self.played.get(c, 0)
            if self.targets(c) or now - since < 3.0 or played < 4:
                continue
            name = '%s%02d' % (chr(64 + self.port), c)
            if any(i not in self.lasts for i in self.inputs):     # never heard, like an empty Sampler: could be it
                continue
            if not any((c, i) not in self.not_it for i in list(self.lasts)):
                none.append('%s (MIDI input port %d, channel %d)' % (name, self.port, c))
            elif played >= 48:
                unclear.append(name)
            else:
                continue
            self.waiting.pop(c, None)
        if none:
            text = 'no instrument for ' + ', '.join(sorted(none)[:4]) + (' and %d more' % (len(none) - 4) if len(none) > 4 else '')
        elif unclear:
            text = "can't tell which instrument plays %s. Put that in front of its name" % ', '.join(unclear)
        else:
            return
        self.hint_at = now + 5.0
        self.hint = 'Domino Link: ' + text
        try:
            ui.setHintMsg(self.hint)
        except Exception:
            pass

    # ------------------------------------------------------ MIDI input --
    def on_midi(self, event):
        kind, c = event.status & 0xF0, (event.status & 0x0F) + 1
        now = self.clock()
        if self.fresh:
            self.refresh()
        if event.status == 0xF0:
            sysex = event.sysex or b''
            if len(sysex) >= 5 and sysex[1] == 0x7D and sysex[2] == 0x14:
                event.handled = True     # from the Domino add-on: F0 7D 14 n F7, n: 1 = select the catcher,
                self.due.append(sysex[3])                    # 2 = playback starts, 4 = the user works in Domino
                self.sysex_at = now
                return
        if event.status == 0xF4:         # from another copy of this script
            event.handled = True
            sysex = event.sysex or b''
            if len(sysex) >= 4 and sysex[1] == 0x7D and sysex[2] == 0x19:
                self.due.append(None)
            return
        soon = 0 <= now - self.sysex_at < 0.05               # no FL functions then, if possible
        if soon and kind == 0x90 and event.data2 > 0 and self.stay and self.instead is not None \
                and all(n is not None and n & 4 for n in self.due):          # the catcher is selected already
            self.note(c, event.data1, now, False)
            return
        if soon and self.inputs and (kind == 0xB0 and event.data1 not in PASS_CC and event.data1 not in DROP_CC
                                     or kind in (0xD0, 0xE0)):
            event.handled = True
            self.later.append((c, kind, event.data1, event.data2))
            return
        self.settings()
        self.catch_up()
        self.look(now)
        if kind == 0x90 and event.data2 > 0:     # notes: FL's channel locks route them
            clean = False
            try:
                clean = self.catch(now)
            except Exception:
                self.built = -10.0       # a channel is gone
            if now - self.latest.get(c, -10.0) > 1.0:        # inputs may have been changed meanwhile
                self.sure.pop(c, None)
                for i in self.inputs:
                    self.quiet.pop((c, i), None)
            self.note(c, event.data1, now, clean)
            return
        if kind in (0x80, 0x90):
            self.held.pop((c, event.data1), None)
            return
        if kind == 0xB0 and event.data1 in PASS_CC:
            return
        chosen = None
        if not self.inputs and not self.named:   # nothing listens to this port only: the notes go to the selected channel
            chosen = self.selected()
            if chosen is None:
                return
        event.handled = True
        if kind == 0xB0 and event.data1 in DROP_CC or kind in (0xA0, 0xC0):
            return                       # bank/RPN, polyphonic aftertouch, program change: not forwarded
        if chosen is not None:
            self.send(chosen, kind, event.data1, event.data2)
            return
        self.control(c, kind, event.data1, event.data2)

    def note(self, c, key, now, clean):
        self.latest[c] = now
        self.alone.add(c)
        self.starts.append((now, c, clean))
        self.held[c, key] = [now, set(), False, clean, set()]

    def control(self, c, kind, data1, data2):
        self.last.setdefault(c, {})[kind, data1 if kind == 0xB0 else 0] = (kind, data1, data2)
        to = self.targets(c)
        if not to:
            self.waiting.setdefault(c, self.clock())
        for i in to:
            self.send(i, kind, data1, data2)

    def catch_up(self):
        while self.later:
            self.control(*self.later.pop(0))

    def send(self, idx, kind, data1, data2):
        try:
            if kind != 0xE0 and not anywhere(plugins.isValid, idx, -1):
                return                   # FL's Sampler has no controllers, only the pitch
            rec = anywhere(channels.getRecEventId, idx)
            flags = midi.REC_MIDIController  # like a linked controller: FL records it as automation
            if kind == 0xB0:
                general.processRECEvent(rec + midi.REC_Chan_Plugin_First + CC_PARAM + data1,
                                        data2 * midi.FromMIDI_Max // 127, flags)
            elif kind == 0xD0:
                general.processRECEvent(rec + midi.REC_Chan_Plugin_First + AFTERTOUCH_PARAM,
                                        data1 * midi.FromMIDI_Max // 127, flags)
            elif kind == 0xE0:
                # FL's channel pitch spans -4800..+4800 cents; the channel's bend range (2 semitones unless
                # changed) is what a full pitch bend means, and FL hands it to the VST as MIDI pitch bend
                bend = ((data1 | (data2 << 7)) - 8192) / 8192.0
                cents = bend * anywhere(channels.getChannelPitch, idx, 2) * 100
                general.processRECEvent(rec + midi.REC_Chan_Pitch, int((cents + 4800) / 9600 * midi.FromMIDI_Max), flags)
        except Exception:
            self.built = -10.0           # the channel is gone


def spell(name, most=28):
    """A name for a SysEx message: 7 bits a byte, other letters as 1 and three bytes."""
    out = []
    for letter in (name if len(name) <= most else name[:most - 1] + '\u2026'):
        n = ord(letter)
        out += [n] if 32 <= n < 127 else [1, n >> 14 & 127, n >> 7 & 127, n & 127]
    return out


def slot_of(name):
    """'A01' / 'B10 drums' -> (port 1..16, MIDI channel 1..16)"""
    name = (name or '').strip()
    if len(name) >= 3 and 'A' <= name[0].upper() <= 'P' and name[1:3].isdigit() \
            and (len(name) == 3 or not name[3].isdigit()):
        ch = int(name[1:3])
        if 1 <= ch <= 16:
            return ord(name[0].upper()) - 64, ch
    return None


def fmt_ms(ms):
    ms = max(0, int(ms))
    return '%d:%02d.%03d' % (ms // 60000, (ms // 1000) % 60, ms % 1000)


# ------------------------------------------------------------ FL callbacks --
_link = None
_router = None
_ticks = [0]


def _tick_clock():
    # fallback clock if the time module is missing: OnIdle runs roughly every 20 ms
    return _ticks[0] * 0.02


def OnInit():
    global _link, _router
    port = device.getPortNumber()
    if 1 <= port <= 16 and device.getName() != 'SysEx':
        # one of Domino's instrument ports
        if FORWARD_CONTROLLERS:
            _router = PortRouter(port, _clock or _tick_clock)
            _router.rebuild()
        return
    _link = Link(_clock or _tick_clock)
    _link.fl_playing = transport.isPlaying()
    try:
        # FL's own master sync on this port would loop back through loopMIDI
        # and look like Domino playing, so make sure it is off
        if device.getMasterSync():
            device.setMasterSync(False)
    except Exception:
        pass
    _link.hint('ready (listening on port %d)' % port)


def OnDeInit():
    global _link, _router
    if _router is not None:
        try:
            _router.back()
        except Exception:
            pass
    _link = None
    _router = None


def OnMidiIn(event):
    if _router is not None:
        _router.on_midi(event)
        return
    if _link is None:
        return
    status = event.status
    if status == 0xF1:                      # MTC quarter frame
        _link.on_quarter_frame(event.data1)
        event.handled = True
    elif status == 0xF8:                    # MIDI clock (FL 21.0 does not pass it to scripts anyway)
        _link.on_clock()
        event.handled = True
    elif status in (0xFA, 0xFB, 0xFC, 0xF2, 0xFE):
        event.handled = True                # Domino does not send these; ignore if others do
    elif status == 0xF4:                    # from another copy of this script
        sysex = event.sysex or b''
        if len(sysex) >= 20 and sysex[1] == 0x7D and sysex[2] == 0x18:
            _link.on_players(sysex)
        event.handled = True
    elif status == 0xF0:
        sysex = event.sysex or b''
        if len(sysex) >= 7 and sysex[1] == 0x7D and sysex[2] in (0x10, 0x13):
            # tempo from the Domino add-on: F0 7D 10 bpm*100 (3 x 7 bit) F7, with 13 while Domino is stopped
            tempo = ((sysex[3] << 14) | (sysex[4] << 7) | sysex[5]) * 10
            if sysex[2] == 0x13:
                _link.set_next_tempo(tempo)
            elif FOLLOW_TEMPO:
                _link.due_tempo = tempo
            event.handled = True
        elif len(sysex) >= 6 and sysex[1] == 0x7D and sysex[2] == 0x11:
            # recording offset from the Domino add-on: F0 7D 11 ms (2 x 7 bit) F7
            _link.due_offset = (sysex[3] << 7) | sysex[4]
            event.handled = True
        elif len(sysex) >= 5 and sysex[1] == 0x7D and sysex[2] == 0x12:
            # live sync from the Domino add-on: F0 7D 12 (1 = the Domino Live plugin moves FL, 0 = not) F7
            _link.set_live(sysex[3] == 1)
            event.handled = True
        elif len(sysex) >= 7 and sysex[1] == 0x7D and sysex[2] == 0x17:
            _link.on_question(sysex[3], sysex[4], sysex[5])
            event.handled = True
        elif len(sysex) >= 4 and sysex[1] == 0x7D and sysex[2] == 0x15:
            event.handled = True            # our own answer coming back through loopMIDI
        elif len(sysex) >= 5 and sysex[1] == 0x7F and sysex[3] == 0x01 and sysex[4] == 0x01:
            _link.on_full_frame(sysex)
            event.handled = True
        elif len(sysex) >= 4 and sysex[1] == 0x7F and sysex[3] == 0x06:
            event.handled = True            # our own MMC coming back through loopMIDI
        elif len(sysex) >= 4 and sysex[1] == 0x7E and sysex[3] == 0x06:
            event.handled = True            # identity request Domino sends at startup


def OnIdle():
    _ticks[0] += 1
    if _link is not None:
        _link.on_idle()
    elif _router is not None:
        _router.on_idle()
