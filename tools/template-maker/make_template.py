# Build an FL Studio template whose instrument channels are locked to one or two Domino ports.
#   python make_template.py <port letters, e.g. A or AB> <output .flp> [--live]
# Starts from FL's empty project plus 16 (one port) or 32 (two ports) clones of its Sampler, saved by FL 21.0.3
# (template_base.flp / template_base33.flp), and writes:
#   - channel 0 "catcher - keep selected": unlocked, on the master
#   - "<port>01".."<port>16" per port: "Receive notes from" = loopMIDI port N, MIDI channel 1-16,
#     each on its own mixer track with the same name
#   - an "end of song" clip at bar 500 on the last playlist track: without anything in the playlist FL's
#     song position stays at 0, and the Domino Link script could neither read nor set it
# With --live, for live sync, also:
#   - a pattern "Domino <port>01".."Domino <port>16" per channel, each with its clip at the start of its own
#     playlist track (the Domino Live plugin fills the patterns; nothing but a project file can place clips)
#   - the Domino Live plugin in the first slot of the mixer track after the channels
#   - Song mode, which FL otherwise only gets when the project is saved in it
#   - FL's finest timebase, 960 ticks per beat: every Domino position (480) has an exact place in it
# Open the result in FL once and save it into Documents\Image-Line\FL Studio\Projects\Templates\<group>\<name>\<name>.flp.
import sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import flp

LOCK_OFFSET = 116      # in event 215 (channel parameters): int32 port (-2 = not locked), int32 MIDI channel (-1 = all)
MIXER_COLOR = 4866100  # what FL itself writes when it names a mixer track
END_BAR = 500
END_PATTERN = 2
# one playlist clip and one note as FL 21 writes them (positions/ids are filled in below)
CLIP = bytes.fromhex('80040000005001508004000 0f3010000780040004064808 0ffffffffffffffff01000000'.replace(' ', '')) + bytes(24)
NOTE = bytes.fromhex('000000000040000018000000 3c00000078000000406480 80'.replace(' ', ''))

letters, dst, live = sys.argv[1].upper(), sys.argv[2], '--live' in sys.argv[3:]
ports = ['ABCDEFGHIJKLMNOP'.index(c) + 1 for c in letters]   # Domino port A-P -> loopMIDI "1"-"16" -> FL port 1-16
here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, 'template_base.flp' if len(ports) == 1 else 'template_base33.flp')
fmt, nch, ppq, evs = flp.load_raw(src)
slots = {}                                                   # channel index -> (port, midi channel 1-16, name)
for k, (letter, port) in enumerate(zip(letters, ports)):
    for n in range(1, 17):
        slots[16 * k + n] = (port, n, '%s%02d drums' % (letter, n) if n == 10 else '%s%02d' % (letter, n))
names = {0: 'catcher - keep selected'}
names.update({i: s[2] for i, s in slots.items()})
if nch < len(names):                                         # three ports or more: more copies of the last channel
    first = next(i for i, e in enumerate(evs) if e == (64, nch - 1))
    last = next(i for i in range(first, len(evs)) if evs[i][0] == 99)   # the playlist comes next
    copy = evs[first:last]
    more = [e for n in range(nch, len(names)) for e in [(64, n)] + copy[1:]]
    evs[last:last] = more
    nch = len(names)
assert nch == len(names), 'base project has %d channels, need %d' % (nch, len(names))

if live:
    ppq = 960
bar = 4 * ppq
clip = bytearray(CLIP)
struct.pack_into('<IHHIH', clip, 0, (END_BAR - 1) * bar, 20480, 20480 + END_PATTERN, bar, 0)   # track_rv 0 = track 500
clips = [bytes(clip)]
note = bytearray(NOTE)                                        # one short note on the silent catcher
pattern = [(65, END_PATTERN), (193, ('end of song (keep)\0').encode('utf-16-le')), (224, bytes(note))]
if live:
    for i, (port, n, name) in slots.items():
        struct.pack_into('<IHHIH', clip, 0, 0, 20480, 20480 + END_PATTERN + i, bar, 500 - i)   # track i
        clips.append(bytes(clip))
        pattern += [(65, END_PATTERN + i), (193, ('Domino %s\0' % name[:3]).encode('utf-16-le'))]

def utf16(t):
    return (t + '\0').encode('utf-16-le')
def live_plugin(track):                                      # an effect in slot 0, as FL writes it
    where = struct.pack('<13i', track, 0, 2, 0, 0x160, 0, 0, 0, 0, 60, 60, 0, 0)
    return [(201, utf16('Domino Live')), (212, where), (155, 0), (128, 5656904), (213, bytes(4))]


out = []
cur = None
named = set()
insert = -1
patterns_added = False
for i, (eid, val) in enumerate(evs):
    if eid == 64 and not patterns_added:                     # patterns come before the first channel
        out += pattern
        patterns_added = True
    if eid == 64:                                            # a new channel block starts
        cur = val
    elif eid == 203 and cur in names and cur not in named:   # channel name
        named.add(cur)
        val = (names[cur] + '\0').encode('utf-16-le')
    elif eid == 215 and cur in names:                        # channel parameters: the MIDI input lock
        v = bytearray(val)
        port, ch = (-2, -1) if cur == 0 else (slots[cur][0], slots[cur][1] - 1)
        struct.pack_into('<ii', v, LOCK_OFFSET, port, ch)
        val = bytes(v)
    elif eid == 22 and cur is not None and insert < 0:       # channel's mixer track
        val = cur if cur in slots else 0
    elif eid == 200 and live:                                # who FL is licensed to: nobody's business
        val = bytes(2)
    elif eid == 9 and live:                                  # Song mode
        val = 1
    elif eid == 233:                                         # playlist clips of the arrangement
        val = bytes(val) + b''.join(sorted(clips))
    elif eid == 42 and i + 1 < len(evs) and evs[i + 1][0] == 236:   # a mixer track block starts
        insert += 1
        cur = None
        if insert in slots and val == 0:
            out += [(149, MIXER_COLOR), (42, 1), (204, (slots[insert][2] + '\0').encode('utf-16-le'))]
            continue
        if live and insert == len(slots) + 1:
            out += [(149, MIXER_COLOR), (42, 1), (204, utf16('Domino Live'))]
            continue
    elif eid == 98 and val == 0 and live and insert == len(slots) + 1:
        out += live_plugin(insert)
    out.append((eid, val))
assert len(named) == len(names)
flp.save_raw(dst, fmt, nch, ppq, out)
print('wrote', dst, 'ports', ', '.join('%s=%d' % lp for lp in zip(letters, ports)))
