"""What the manuals say: Bay Mud's and Workshop Cardputer's, as lists of blocks.

tools/make_manual.py draws each list twice, as an A5 PDF and as HTML pages for the web
flasher, so the words live here once. A block is a tuple:

    ("chapter", code, title, lede)   a new chapter; code is the header's pill
    ("h2", text, room)               a heading; room is the space it needs on a PDF page
    ("p", text, style)               a paragraph: "body" or "dim"
    ("bullets", [text, ...])
    ("table", rows, widths, header)  widths in points of the PDF's text width, W
    ("code", text)
    ("screens", [(name, caption), ...], cols)
    ("big", name, caption)

Screens are named as tools/ui_render saves them. In text, <k>Fn+x</k> is a key,
<m>Synth</m> is something on the screen, and <b> is bold.
"""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent

# The PDF's text width, in points: A5 less 13mm each side. Column widths are given in it.
W = 345.83


def chapter(code, title, lede=None):
    return [("chapter", code, title, lede)]


def h2(text, room=130):
    # By default enough room for a heading and a row of screens, so a heading never ends a
    # PDF page.
    return [("h2", text, room)]


def P(text, style="body"):
    return ("p", text, style)


def bullets(items):
    return [("bullets", items)]


def table(rows, widths, header=True):
    return [("table", rows, widths, header)]


def code(text):
    return [("code", text)]


def screens(pairs, cols=2):
    return [("screens", pairs, cols)]


def big_screen(name, caption):
    return [("big", name, caption)]


# ---- Bay Mud ----

def device_rows():
    kinds = {
        "Hologram Microcosm": "Pedal", "Chase Bliss Onward": "Pedal",
        "Chase Bliss Lost and Found": "Pedal", "Chase Bliss Brothers": "Pedal",
        "Chase Bliss Brothers 82": "Pedal", "Chase Bliss Bad Mood": "Pedal",
        "Synthstrom Deluge": "Groovebox", "Novation Circuit Rhythm": "Groovebox",
        "Woovebox": "Groovebox",
    }
    rows = [["Device", "Kind", "Setups", "Channel"]]
    for csv in sorted((ROOT / "midi/devices").glob("*.csv"), key=lambda p: p.stem.lower()):
        setups = ROOT / "midi/setups" / f"{csv.stem}.txt"
        text = setups.read_text() if setups.exists() else ""
        count = len(re.findall(r"^setup\s*=", text, re.M))
        channel = re.search(r"^channel\s*=\s*(\d+)", text, re.M)
        name = csv.stem.replace("Tooro", "T&ouml;&ouml;r&ouml;").replace("Brothers 82", "Brothers '82")
        rows.append([name, kinds.get(csv.stem, "Synth"), str(count),
                     channel.group(1) if channel else "slot's"])
    return rows


def bay_mud():
    s = []

    # ---- Starting
    s += chapter("START", "Getting started",
                 "Bay Mud turns the Cardputer into one of three instruments. It runs one mode at "
                 "a time and starts in the one you used last.")
    s += table([
        ["Mode", "What it's for"],
        ["<m>Guitar Synth</m>", "A six-voice synth played from a Fishman TriplePlay or any MIDI "
         "controller, one voice per string, with presets, macros, effects and MIDI learn."],
        ["<m>Sequencer</m>", "An 8-track MIDI sequencer with arps, MIDI effects, step entry and "
         "live recording, playing the internal synth or your own gear."],
        ["<m>LFO</m>", "16 LFOs and envelopes sent to CCs on external gear, free-running or "
         "following MIDI clock, with presets for real devices."],
    ], [62, W - 62])
    s += h2("Power on")
    s += [P("Slide the side switch on. The Bay Mud splash shows while the board starts.")]
    s += screens([("splash_waiting", "The splash, waiting for a key"),
                  ("splash_waiting_errors", "A problem at start-up is listed under it")])
    s += [P("When <m>Press any key</m> shows, any key opens the mode. That key does nothing else, "
            "so it can't change a setting by accident. The engines are already running, so MIDI "
            "plays while the splash is up. The System page can turn off the wait and the "
            "startup sound.")]
    s += h2("Changing mode")
    s += [P("<k>Fn+`</k> opens the mode menu on any page. Picking a mode restarts the board into "
            "it, so only that mode's engines use memory.")]
    s += screens([("mode_menu", "The mode menu"), ("mode_menu_confirm", "Switching asks first")])
    s += [P("<b>Hold <k>`</k> while powering on</b>, during the first couple of seconds, to start "
            "as a USB device and open the mode menu. The USB role is remembered across power-off, "
            "so this is the way back to a computer from host mode.")]
    s += h2("Workshop Cardputer")
    s += [P("Workshop Cardputer is a second firmware for the same board. It writes program cards "
            "for the Music Thing Modular Workshop Computer, and has its own manual. The two can "
            "both be on the board, and with Workshop Cardputer there, the mode menu has a fourth "
            "row for it.")]
    s += screens([("mode_menu_two_firmwares", "Workshop Cardputer in the mode menu"),
                  ("mode_menu_two_firmwares_confirm", "It asks before restarting")])
    s += [P("Picking it restarts into Workshop Cardputer, and the board stays in it across "
            "power-off. Its own <k>Fn+`</k> comes back to Bay Mud, in the mode you used last. "
            "Neither firmware touches the other's settings or files.")]

    # ---- Keys
    s += chapter("KEYS", "Keys and the screen",
                 "Every mode uses the same keys to move around, so once you know one page you know "
                 "them all.")
    s += table([
        ["Key", "What it does"],
        ["<k>;  .  ,  /</k>", "Up, down, left, right. On a page where letters play notes, hold "
         "<k>Fn</k> with them"],
        ["<k>-  =</k>", "Change the selected value. Hold <k>Shift</k> or <k>Fn</k> for bigger "
         "steps"],
        ["<k>Enter</k>", "Open, toggle or confirm"],
        ["<k>`</k> or <k>Del</k>", "Back"],
        ["<k>Tab</k>, <k>Shift+Tab</k>", "Next or previous page"],
        ["<k>Fn+1</k> to <k>Fn+9</k>", "Go straight to a page"],
        ["<k>Fn+`</k>", "Mode menu, with Workshop Cardputer when it's on the board"],
        ["<k>Fn+x</k>", "Panic: all notes off, on any screen"],
        ["<k>Fn+b</k>", "Restart into the flasher, after a confirm"],
    ], [70, W - 70])
    s += [P("Questions start on <b>No</b>, so a stray <k>Enter</k> does nothing. Left and right "
            "switch to Yes, or press <k>y</k>. Short messages, like the panic note, pop up at the "
            "bottom for a moment.")]
    s += screens([("flasher_confirm", "A question starts on No"),
                  ("panic_toast", "Fn+x silences everything")])
    s += h2("The header")
    s += [P("Every page has the same strip along the top: the mode on the left, the page's name, a "
            "dot for each page, the USB state, and the battery at the right edge. <m>USB</m> turns "
            "green when a computer has connected, and in host mode <m>HOST</m> turns green once a "
            "MIDI device answers.")]
    s += table([
        ["Battery icon", "Means"],
        ["Fill and a number", "On battery. Green, amber below 40%, red below 15%"],
        ["Yellow lightning bolt", "Charging: plugged in with the side switch on"],
        ["Blue plug", "On USB with the side switch off. The battery is cut off and isn't charging"],
    ], [86, W - 86])
    s += [P("The board has no charge-status line, so it works the state out from the battery's "
            "voltage. A charger already plugged in at power-on isn't noticed until it's replugged, "
            "and the bolt stays on after the battery is full, until you unplug.", "dim")]

    # ---- Guitar Synth
    s += chapter("SYNTH", "Guitar Synth",
                 "Six voices, one per string, played from a MIDI guitar or any controller over "
                 "USB or DIN.")
    s += big_screen("synth_perform", "Perform: the preset, and a meter for each string")
    s += table([
        ["Page", "What's on it"],
        ["<m>1 Perform</m>", "The preset, each string's note and bend, voices and CPU. Left and "
         "right, or <k>-</k> and <k>=</k>, change preset. <k>Enter</k> opens the preset list"],
        ["<m>2 Sound</m>", "Macros and effects, and saving the sound as a user preset"],
        ["<m>3 Guitar</m>", "Pickup mode, first channel, string order, bend range, velocity gate "
         "and hold-off"],
        ["<m>4 MIDI learn</m>", "Program change on or off, and a CC for each macro"],
        ["<m>5 Monitor</m>", "Incoming MIDI, newest first, and the last note on each channel"],
        ["<m>6 Keys</m>", "Play the synth from the keyboard, <k>a</k> as C. <k>-</k> and "
         "<k>=</k> change octave"],
        ["<m>7 System</m>", "Settings shared by every mode"],
    ], [66, W - 66])
    s += h2("Presets")
    names = ["Tidal Strings", "Slow Whale", "Solina Dust", "Glass Fog", "Mud Bloom", "Tine EP",
             "Bell Tine", "Wurly Bark", "Clean Keys", "Round Bass", "Glide Lead", "Acid Rail",
             "Fat Unison", "Six Synths", "String Tower", "Orbit Choir"]
    grid = [[f'<font name="Pixel" color="#8E93A2">F{i * 4 + j + 1:02d}</font> {names[i * 4 + j]}'
             for j in range(4)] for i in range(4)]
    s += table(grid, [W / 4] * 4, header=False)
    s += [P("16 factory presets, <m>F01</m> to <m>F16</m>, and 16 user slots, <m>U01</m> to "
            "<m>U16</m>. Left and right go through the factory presets, then your saved ones. A "
            "<m>*</m> after the name means the sound has changed since it was saved.")]
    s += screens([("synth_preset_list", "Enter on Perform: every preset"),
                  ("synth_perform_user_edited", "A user preset with unsaved changes")])
    s += h2("Macros and effects")
    s += [P("Macros shape a factory preset without a full patch editor.")]
    s += table([
        ["Macro", "Changes", "Range"],
        ["Brightness", "Filter cutoff, or FM index", "±2 octaves"],
        ["Resonance", "Filter resonance (not on FM presets)", ""],
        ["Attack, Release", "Amp and filter envelope times", "/8 to x8, /4 to x4"],
        ["Character", "Detune on pads, index decay on FM, sub level on mono", ""],
        ["Glide", "Mono presets only", "0 to 400ms"],
        ["Ensemble, delay, reverb", "The effect settings", ""],
    ], [70, W - 70 - 62, 62])
    s += [P("The first five read 0 for the preset as designed. Filter, detune, FM, glide and the "
            "effects change notes already sounding; attack and release apply from the next note.")]
    s += screens([("synth_sound", "Sound: macros and effects"),
                  ("synth_save_as", "Save as new asks for a name")])
    s += h2("Saving")
    s += bullets([
        "<b>Save as new</b> asks for a name and takes the first free user slot.",
        "On a user preset, <b>Save</b> overwrites it and <b>Delete</b> removes it.",
        "<b>Revert</b> goes back to the saved sound.",
    ])
    s += h2("Guitar setup")
    s += [P("<b>Pickup mode</b> is <m>Auto</m>, <m>Mono</m> (one channel per string, for a "
            "TriplePlay) or <m>Poly</m> (one channel). <b>First channel</b> and <b>String order</b> "
            "say which channel is which string. <b>Bend range</b> matches the guitar's, "
            "<b>Velocity gate</b> drops ghost notes, and <b>Hold-off</b> waits a few milliseconds "
            "to filter the glitches a pickup makes on the attack.")]
    s += screens([("synth_guitar", "Guitar setup"), ("synth_keys", "Keys: play from the keyboard")])
    s += h2("Program change and MIDI learn")
    s += [P("Program change 0 to 15 picks <m>F01</m> to <m>F16</m>, and 16 to 31 picks <m>U01</m> "
            "to <m>U16</m>. To learn a control, select a macro on MIDI learn, press <k>Enter</k>, "
            "then move the control: that CC on that channel now sets the macro from 0 to 100%. "
            "<k>Del</k> clears it. Each control drives one macro.")]
    s += screens([("synth_learn", "MIDI learn"),
                  ("synth_monitor", "Monitor: U is USB and D is DIN")])

    # ---- Sequencer
    s += chapter("SEQ", "Sequencer",
                 "Eight tracks of steps, each sent to the internal synth or to your gear, with "
                 "arps and MIDI effects on top.")
    s += big_screen("seq_patterns", "Patterns: all 8 tracks and the playhead")
    s += table([
        ["Page", "What's on it"],
        ["<m>1 Patterns</m>", "All 8 tracks of the pattern. Up and down, or <k>1</k> to "
         "<k>8</k>, pick a track. Left and right change pattern; <k>-</k> and <k>=</k> change "
         "tempo"],
        ["<m>2 Steps</m>", "The selected track's steps, 16 at a time"],
        ["<m>3 Track</m>", "Output, channel, the synth's sound, voices and level, length, step "
         "size, mute, arp and MIDI effects"],
        ["<m>4 Project</m>", "Tempo, clock, the synth's effects, pattern length, clearing, and 8 "
         "save slots"],
        ["<m>5 System</m>", "Settings shared by every mode"],
    ], [66, W - 66])
    s += [P("<k>Space</k> starts and stops on every page. On Patterns, <k>m</k> mutes the track, "
            "<k>t</k> taps the tempo, <k>r</k> arms recording, and <k>Enter</k> opens Steps.")]
    s += h2("Where tracks go")
    s += [P("Each track goes to an <b>output</b>: <m>MIDI out</m> (USB and DIN together), the "
            "internal <m>Synth</m>, or a synth profile from the SD card. Routing is by channel, so "
            "if any track sends a channel to the synth, every note on that channel goes there. "
            "Clock always goes out. A new project starts with track 1 on the synth, so it makes "
            "sound on headphones straight away.")]
    s += h2("Synth sounds")
    s += screens([("seq_track", "Track: a synth track's sound, voices and level"),
                  ("seq_project", "Project: Synth FX sets the shared effects")])
    s += [P("Each track on the synth picks its own sound on Track, in the rows under "
            "<b>Channel</b>:")]
    s += bullets([
        "<b>Sound</b> is one of the 16 factory presets. A preset with a different sound per "
        "string plays its first string's sound here.",
        "<b>Voices</b> is how many of the synth's six voices the track may use, 1 to 6. A track at "
        "its limit takes over its own oldest note, so a pad can't cut off the bass. The six are "
        "shared, so tracks that add up to more than six still take from each other once all six "
        "sound. A Mono preset always uses one voice and glides between held notes.",
        "<b>Level</b> turns the track down against the others.",
    ])
    s += [P("The sound belongs to the channel, so two synth tracks on one channel share the lower "
            "track's sound, and the upper one shows <m>T1's</m> (or whichever track) in orange. "
            "Switching a track to Synth moves it to its own channel when another synth track has "
            "its channel. The effects are shared by every track, and come from the preset chosen "
            "as <b>Synth FX</b> on Project.")]
    s += h2("Editing steps")
    s += screens([("seq_steps", "Steps: notes, velocity bars and ratchets"),
                  ("seq_steps_keys", "Key entry: the keys become a piano")])
    s += table([
        ["Key", "On the Steps page"],
        ["Arrows", "Move the cursor. Up and down move 8 steps; past 16, the grid pages"],
        ["<k>Enter</k>", "Add the track's last note to an empty step, or clear a step"],
        ["<k>Del</k>", "Clear the step"],
        ["<k>n  v  g  p  x</k>", "Pick what <k>-</k> and <k>=</k> change: note, velocity, gate, "
         "probability or ratchet"],
        ["<k>-  =</k>", "Change it. <k>Shift</k> moves an octave, or 10, or 25%"],
        ["<k>e</k>", "Key entry: <k>a</k> is C, <k>-</k> and <k>=</k> change octave, <k>Enter</k> "
         "moves on, <k>`</k> leaves"],
        ["<k>r</k>", "Recording on or off"],
    ], [62, W - 62])
    s += [P("A filled step is orange on a synth track and blue on a MIDI track. A dim note name "
            "means the step's probability is under 100%, the bar is velocity, and <m>x3</m> is a "
            "ratchet.")]
    s += h2("Recording")
    s += [P("In key entry while stopped, each key adds that note to the cursor's step, or removes "
            "it. While playing, the keys play the track live, and with recording on they're "
            "written in, on the nearest step, with their velocity and a gate from how long they "
            "were held. Notes from USB or DIN record the same way.")]
    s += h2("Arps and MIDI effects")
    s += screens([("seq_track_scrolled", "Further down Track: length, mute and the arp")])
    s += table([
        ["Setting", "Choices"],
        ["Arp", "Off, Up, Down, Up-down, Random, As played, with rate, octaves and gate"],
        ["Transpose, Chord", "Chord adds Octave, Fifth, Power, Major, Minor, Sus2, Sus4, Major 7 "
         "or Minor 7"],
        ["Scale, Root", "Chromatic, Major, Minor, Dorian, Phrygian, Lydian, Mixolydian, Harmonic "
         "minor, and both pentatonics"],
        ["Echo", "Repeats, time and decay"],
        ["Humanize", "Timing and velocity"],
        ["Velocity", "As played, Fixed, Scale or Compress, with an amount"],
    ], [70, W - 70])
    s += h2("Saving projects")
    s += [P("The project in use is kept in flash and saved 5 seconds after your last edit, so it "
            "survives a restart. Project has 8 save slots; saving over a used slot, loading and "
            "starting a new project all ask first. Projects saved before tracks had their own "
            "sounds play every track with the preset that was the project's.")]
    s += screens([("seq_patterns_queued_rec", "A queued pattern, and recording armed")])

    # ---- LFO
    s += chapter("LFO", "LFO",
                 "16 slots, each sending an LFO or an envelope to one CC on its own channel. "
                 "There's no internal synth in this mode: it's all for your gear.")
    s += big_screen("lfo_slots", "Slots: each slot's CC, channel and live value")
    s += table([
        ["Page", "What's on it"],
        ["<m>1 Slots</m>", "The 16 slots, 8 at a time. Up and down pick a slot, left and right "
         "switch eights, <k>Enter</k> edits, <k>Del</k> turns a slot off, <k>l</k> loads a setup"],
        ["<m>2 Edit</m>", "The slot's source, device, channel, CC, low and high, then the LFO or "
         "envelope"],
        ["<m>3 Scope</m>", "The slot's value over the last 6 seconds"],
        ["<m>4 Clock</m>", "Tempo, clock source, sending clock, CC rate, which notes fire "
         "envelopes, and reset"],
        ["<m>5 System</m>", "Settings shared by every mode"],
    ], [66, W - 66])
    s += [P("<k>Space</k> starts and stops, <k>t</k> taps the tempo, and <k>-</k> and <k>=</k> "
            "change it on Slots. On the internal clock the LFOs start moving as soon as the mode "
            "starts.")]
    s += h2("LFOs")
    s += screens([("lfo_edit_lfo", "Edit: an LFO slot"), ("lfo_scope", "Scope: the last 6 seconds")])
    s += [P("Shapes are <m>Sine</m>, <m>Triangle</m>, <m>Ramp</m>, <m>Saw</m>, <m>Square</m>, "
            "<m>S&amp;H</m> and <m>Smooth rnd</m>. Periods go from 1/16 to 16 bars, so they follow "
            "the tempo. <b>Phase</b> offsets a slot against the others, and <b>Restart on note</b> "
            "starts the cycle again on each incoming note. Set Low above High to turn a slot "
            "upside down.")]
    s += h2("Envelopes")
    s += screens([("lfo_edit_env", "Edit: an envelope slot"), ("lfo_scope_env", "An envelope firing")])
    s += [P("Envelopes fire on notes coming in over USB or DIN, from the channel set by <b>Notes "
            "from</b> on Clock, or any. Those notes aren't passed on. <m>Every note</m> fires on "
            "each note, <m>Legato</m> only on a note that starts while none are held, and "
            "<m>Each bar</m> once a bar with no notes needed. Times run from 0 to 4 bars; "
            "<b>One shot</b> runs through decay and release however short the note.")]
    s += h2("Clock and CC rate")
    s += screens([("lfo_clock", "Clock")], cols=2)
    s += [P("On the internal clock, <b>Send clock</b> sends MIDI clock and Start/Stop so other "
            "gear follows. On an external clock, start, stop and tempo come in over USB or DIN, "
            "and nothing is sent back.")]
    s += [P("<b>CC rate</b> <m>Normal</m> sends at most 4 CCs every 2 ticks across all slots, about "
            "384 a second at 120 BPM, which a DIN cable handles easily. <m>Fast</m> doubles it, "
            "for USB only. Only changed values are sent, so slow LFOs barely use any.")]

    # ---- Device presets
    s += chapter("MIDI", "Device presets",
                 "LFO mode knows the CCs of real gear from charts on the SD card, and has "
                 "ready-made setups for each device. It never sends a CC that would save, erase "
                 "or reset a device.")
    s += big_screen("lfo_slots_devices", "Slots on devices, with names from their charts")
    s += h2("The devices", room=250)
    s += table(device_rows(), [W - 150, 56, 42, 52])
    s += [P("Charts come from the <m>pencilresearch/midi</m> database, which covers about 490 "
            "devices. Any chart from it can be copied onto the card unchanged, up to 32. Charts "
            "are CC BY-SA 4.0.", "dim")]
    s += h2("Picking a device and a CC")
    s += screens([("lfo_device_picker", "Enter on Device"),
                  ("lfo_cc_picker", "Enter on CC: the chart by section")])
    s += [P("On the Edit page, <k>Enter</k> on <b>Device</b> lists your synth profiles and then "
            "every chart. On a chart, <k>Enter</k> on <b>CC</b> lists its CCs by section, and "
            "picking one sets Low and High to its whole range. <k>-</k> and <k>=</k> on the CC row "
            "step through the chart. A CC with a few modes is tagged <m>step</m>, one with two "
            "<m>sw</m>, and their values show by name.")]
    s += screens([("lfo_edit_device", "Value names, like Bright room"),
                  ("lfo_cc_picker_deluge", "The Deluge chart's 128 CCs")])
    s += h2("Blocked CCs")
    s += [P("Some CCs act once or change a setting the device saves, so sweeping them would do "
            "damage: on a Bad Mood, any value on CC 56 is a factory reset. A CC is blocked "
            "when:")]
    s += bullets([
        "its chart gives every value the same meaning, like <m>0-127: Erase</m>;",
        "its name says save, erase, undo, copy, retrigger, overdub, stop, record, reset, factory, "
        "write, exit, menu, press, tap tempo or bank select;",
        "its chart says it's saved globally;",
        "or it's 120 to 127, MIDI's channel mode messages, like All sound off.",
    ])
    s += [P("Blocked CCs aren't listed, and <k>-</k> and <k>=</k> skip them. A slot that lands on "
            "one anyway shows <font color=\"#FF5A55\">blocked</font> and sends nothing on that CC "
            "and channel.")]
    s += h2("Loading a setup")
    s += screens([("lfo_load_setup", "l on Slots: this device's setups"),
                  ("lfo_load_setup_confirm", "Slots in use are replaced only after a yes")])
    s += [P("<k>l</k> on Slots lists the selected slot's device's setups. If the slot has no device "
            "yet, it lists the devices first. A setup fills one to four slots from the selected one "
            "on, and sets them to the device. The Chase Bliss setups send on channel 2, those "
            "pedals' default.")]
    s += h2("Writing your own setups")
    s += [P("Setups are text files in <m>/midi/setups</m>, named like the device's chart:")]
    s += code("""
channel = 2        # optional: the channel these slots send on

setup = Slow filter swell
lfo: cc = Cutoff, shape = sine, period = 4 bars, low = 20, high = 100
lfo: cc = Resonance, shape = triangle, period = 8 bars, low = 10, high = 60

setup = Swell on each note
env: cc = Mix, trigger = note, attack = 1/8, decay = 1/2, sustain = 40, release = 1 bar
""")
    s += bullets([
        "<m>cc</m> is a name from the chart, in any case, or a number. Names a chart repeats, like "
        "the Deluge's Attacks, need the number.",
        "LFO lines take <m>shape</m> (sine, triangle, ramp, saw, square, s&amp;h, smooth), "
        "<m>period</m>, <m>phase</m> and <m>restart</m>.",
        "Envelope lines take <m>trigger</m> (note, legato, bar), <m>oneshot</m>, <m>attack</m>, "
        "<m>decay</m>, <m>sustain</m> and <m>release</m>.",
        "Both take <m>low</m>, <m>high</m> and <m>channel</m>; low and high default to the CC's "
        "range.",
        "Lengths are written like the Edit page shows them (1/16, 1/8T, 2 bars) and snap to the "
        "nearest it offers. Up to 8 setups a file, 4 lines each.",
    ])
    s += h2("Notes on the gear")
    s += bullets([
        "Chase Bliss pedals take MIDI on a TRS jack; the original Brothers needs a Midibox.",
        "Brothers '82 has no official chart; its chart comes from one checked on a pedal.",
        "Woovebox only takes cutoff from outside; its other CCs press its buttons, so they're "
        "blocked.",
        "Pluto's manual only lists the CCs it sends. Whether it responds to them is unchecked.",
        "On the Deluge, CCs reach whichever track MIDI Follow is following. On the Circuit "
        "Rhythm, the track on the slot's channel.",
    ])

    # ---- SD card
    s += chapter("SD", "The SD card",
                 "Nothing on the card is required. Without one, the board runs with its "
                 "built-in profiles and no device charts.")
    s += code("""
/profiles/                synth profiles, one .txt per synth
/midi/devices/            device CC charts, pencilresearch CSV
/midi/setups/             ready-made LFO setups, one .txt per device
""")
    s += [P("The firmware repo's <m>midi/</m> folder is ready to copy to the card as "
            "<m>/midi</m>. Files are read at start-up; a mistake in one is listed on the splash "
            "with its file and line, and the rest still load.")]
    s += h2("Synth profiles")
    s += [P("A profile names a synth's CCs, so the Track and LFO pages show <m>74 Cutoff</m> "
            "instead of <m>CC74</m>, and can set the channel it listens on. Up to 24 CCs, and 16 "
            "profiles including the two built in: <m>MIDI out</m>, and the internal <m>Synth</m>.")]
    s += code("""
name = Minilogue XD
channel = 3
port = midi        # midi: USB and DIN; synth: the Cardputer's own
43 = Cutoff
44 = Resonance
""")
    s += [P("Tracks save a profile by its number in name order, so a new file that sorts first "
            "shifts the others. LFO slots save it by name, so they don't move.", "dim")]

    # ---- System
    s += chapter("SYS", "System",
                 "The last page in every mode holds the settings that belong to the board.")
    s += screens([("system", "System"), ("system_scrolled", "Further down")])
    s += table([
        ["Row", "What it does"],
        ["USB role", "Device, for a computer, or Host, for a USB MIDI controller. Changing it "
         "restarts"],
        ["Connection", "What's on the other end of USB"],
        ["USB traffic", "MIDI in, and in host mode packets out and errors"],
        ["Volume", "Output level, 0dB at the default. 1dB steps, or 6dB with Shift"],
        ["Brightness", "5 to 100%"],
        ["SD card", "<k>Enter</k> runs a write and read test"],
        ["Flash storage", "Space used for presets and projects"],
        ["Diagnostics", "CPU, voices, underruns, memory, task stacks, last key and uptime"],
        ["Flash mode", "Restarts into the flasher"],
        ["Startup sound", "On or off"],
        ["Press any key", "Whether the splash waits for a key"],
        ["Battery", "Charge and voltage, or charging, or switched off"],
    ], [64, W - 64])
    s += [P("Settings are saved a couple of seconds after the last change.", "dim")]
    s += h2("USB host mode")
    s += [P("In <m>Host</m> mode the Cardputer powers and reads a USB MIDI controller, like a "
            "minichord, or a USB MIDI interface such as an H4MIDI. To get back to a computer, "
            "hold <k>`</k> at power-on.")]
    s += screens([("system_host_minichord", "Host mode with a minichord"),
                  ("diagnostics", "Diagnostics")])
    s += h2("Updating the firmware")
    s += update_steps("Bay Mud", "app")

    # ---- Quick reference
    s += chapter("REF", "Quick reference")
    s += table([
        ["Everywhere", ""],
        ["<k>Tab</k> / <k>Fn+1-9</k>", "Next page / go to a page"],
        ["<k>Fn+`</k>", "Mode menu"],
        ["<k>Fn+x</k>", "Panic"],
        ["<k>Fn+b</k>", "Restart into the flasher"],
        ["<k>`</k> at power-on", "Start as a USB device, with the mode menu open"],
    ], [80, W - 80])
    s += table([
        ["Guitar Synth", ""],
        ["Left, right", "Preset, on Perform"],
        ["<k>Enter</k>", "Preset list, on Perform"],
        ["<k>Enter</k>, move a control", "Learn it, on MIDI learn"],
    ], [80, W - 80])
    s += table([
        ["Sequencer", ""],
        ["<k>Space</k>", "Play and stop"],
        ["<k>m</k>  <k>t</k>  <k>r</k>", "Mute, tap tempo, record, on Patterns"],
        ["<k>e</k>", "Key entry, on Steps"],
        ["<k>n v g p x</k>", "Note, velocity, gate, probability, ratchet"],
    ], [80, W - 80])
    s += table([
        ["LFO", ""],
        ["<k>Space</k>  <k>t</k>", "Play and stop, tap tempo"],
        ["<k>l</k>", "Load a setup, on Slots"],
        ["<k>Enter</k> on Device or CC", "Pick from a list, on Edit"],
        ["<k>Del</k>", "Turn the slot off, on Slots"],
    ], [80, W - 80])
    return s


def update_steps(name, env):
    """How to update, the same in both manuals."""
    return [
        P("The easiest way is the web flasher at <m>cardputer.philmill.dev</m>, in Chrome or Edge "
          "on a computer. Tick Bay Mud, Workshop Cardputer or both, put the board in download "
          "mode, and flash. Each firmware has its own part of the board, so updating one leaves "
          "the other, your settings and your files alone."),
        *bullets([
            "<b>Download mode, on a running board:</b> plug it in and press <k>Fn+b</k>, or Flash "
            "mode on the System page, and confirm.",
            "<b>On a board that won't start:</b> switch it off and unplug it, hold the <m>G0</m> "
            "button and plug USB back in.",
        ]),
        P(f"From the firmware repo, <m>pio run -e {env} -t upload</m> does the same for {name}.",
          "dim"),
    ]


# ---- Workshop Cardputer ----

def workshop():
    s = []

    # ---- Starting
    s += chapter("START", "Getting started",
                 "Workshop Cardputer writes program cards for the Music Thing Modular Workshop "
                 "Computer, over USB, with no laptop. It knows every card in the Workshop "
                 "Computer's catalogue, fetches their firmware over WiFi, and writes it to the "
                 "card in a Computer's slot.")
    s += table([
        ["Page", "What's on it"],
        ["<m>Cards</m>", "The catalogue: every program card, who made it and what it does. "
         "<k>Enter</k> opens a card"],
        ["<m>Files</m>", "Your own <m>.uf2</m> files, from the SD card"],
        ["<m>Computer</m>", "Whether a Computer is connected and ready, how to connect one, which "
         "card is in its slot, and restarting it"],
        ["<m>Network</m>", "WiFi: joining a network, updating the catalogue, turning it off"],
        ["<m>System</m>", "Brightness, the SD card, battery, memory, Bay Mud and the flasher"],
    ], [62, W - 62])
    s += h2("Power on")
    s += screens([("cards_splash_waiting", "The splash, waiting for a key"),
                  ("cards_list", "Then the Cards page")])
    s += [P("Slide the side switch on. A card drops into a Workshop Computer's panel and its "
            "lights come on. When <m>Press any key</m> shows, any key opens the Cards page; that "
            "key does nothing else. The System page can turn the wait off.")]
    s += [P("The first start after the SD card is filled spends a few seconds reading the "
            "catalogue, with a bar on the Cards page. After that it opens straight away.")]
    s += h2("Keys")
    s += table([
        ["Key", "What it does"],
        ["<k>;  .</k>", "Up and down"],
        ["<k>,  /</k>", "A screenful up or down, on a list"],
        ["<k>Enter</k>", "Open, start or confirm"],
        ["<k>`</k> or <k>Del</k>", "Back"],
        ["<k>Tab</k>, <k>Shift+Tab</k>", "Next or previous page"],
        ["<k>Fn+`</k>", "Restart into Bay Mud, when it's on the board"],
        ["<k>Fn+b</k>", "Restart into the flasher, after a confirm"],
    ], [70, W - 70])
    s += [P("Questions start on <b>No</b>, so a stray <k>Enter</k> does nothing. Left and right "
            "switch to Yes.")]
    s += h2("The header")
    s += [P("The page's name is on the left and the battery on the right, as in Bay Mud. "
            "<m>HOST</m> turns green when a Computer is waiting for a card, and amber when "
            "something else is plugged in.")]

    # ---- Writing a card
    s += chapter("WRITE", "Writing a card",
                 "A program card is the Computer's own flash memory. A Computer reset with no "
                 "card in its slot has nothing to run, so it waits on USB for a new firmware. "
                 "That's the way in.")
    s += big_screen("cards_write_connect", "Enter on a firmware: the steps, and waiting")
    s += table([
        ["", "Do this"],
        ["1", "Pick a firmware, on a card's page or on Files, and press <k>Enter</k>"],
        ["2", "Take the card out of the Computer"],
        ["3", "Tap the Computer's reset button"],
        ["4", "Plug the Computer into the Cardputer's USB-C port"],
        ["5", "When it says <m>Computer found</m>, put the card in. Don't press reset"],
        ["6", "Press <k>Enter</k>, then Yes"],
    ], [24, W - 24])
    s += screens([("cards_write_insert", "Computer found: put the card in now"),
                  ("cards_write_ask", "Enter asks before it erases"),
                  ("cards_write_writing", "Writing"),
                  ("cards_write_done", "Written, read back and checked")])
    s += [P("It checks the file, erases and writes the card, reads back everything it wrote to "
            "compare, and restarts the Computer into the new firmware. A small firmware takes a "
            "few seconds; a 16MB one takes minutes. Keep the Computer plugged in and powered "
            "until it's done.")]
    s += [P("With the card already in, holding the boot button behind the top knob and tapping "
            "reset gets to the same waiting state.")]
    s += h2("The cable and power")
    s += [P("A USB-C to USB-A cable from the Cardputer, into a USB OTG adapter on the Computer, "
            "works. A plain USB-C to USB-C cable hasn't been tried.")]
    s += [P("The Workshop System has to be switched on: it powers the Computer. The Cardputer "
            "doesn't put power on its USB port. It goes the other way: the Computer powers the "
            "Cardputer, enough to run it with its battery switched off.")]
    s += [P("How much current the Cardputer takes from the Computer hasn't been measured yet, "
            "and the Computer's port is meant for about 150mA. Nothing has gone wrong so far, "
            "but treat it as unknown.", "dim")]
    s += h2("What it checks")
    s += bullets([
        "<b>The file</b>, before anything is sent: every part is for the Computer's chip, fits on "
        "the card, and is in order. A file that fails isn't written at all.",
        "<b>That a card is there.</b> The Computer can't say, so the Cardputer reads back the "
        "start of what it wrote straight away.",
        "<b>That the card is big enough.</b> Cards are 2MB or 16MB. A firmware too big for the "
        "card is stopped before most of it is written.",
        "<b>Everything, at the end.</b> All of it is read back and compared before the Computer "
        "is restarted.",
    ])
    s += [P("Only the part of the card the firmware uses is erased; nothing past its end is "
            "touched.", "dim")]
    s += h2("When a write fails")
    s += screens([("cards_write_failed_nocard", "Nothing in the slot"),
                  ("cards_write_failed_link", "The cable came out, or the Computer stopped"),
                  ("cards_write_failed_small", "A 16MB firmware on a 2MB card")], cols=2)
    s += [P("A card that failed partway is left half written, and won't run until a write "
            "succeeds. After a pulled cable, plug it back in and press <k>Enter</k>: the Computer "
            "is still waiting. If the Computer stopped answering, start again from step 2.")]
    s += [P("Nothing happens when it's plugged in? Power the Workshop System off and on with the "
            "cable in.")]

    # ---- Cards
    s += chapter("CARDS", "The catalogue",
                 "Every program card the Workshop Computer site lists, with who made it, what it "
                 "does, and its firmware.")
    s += big_screen("cards_list", "Cards: a green square means it's on the SD card")
    s += table([
        ["On the list", "Means"],
        ["Green square", "The card's firmware is on the SD card"],
        ["Hollow square", "Some of its firmware is on the SD card"],
        ["No square", "Not on the SD card yet. With WiFi, it's fetched when you write it"],
        ["<m>beta</m>, <m>wip</m>", "Its maker says it's not finished"],
        ["<m>16MB</m>", "It needs a 16MB card"],
        ["<m>no firmware</m>", "The catalogue lists the card, but no firmware for it"],
    ], [80, W - 80])
    s += table([
        ["Key", "On Cards"],
        ["<k>;  .</k>", "Up and down"],
        ["<k>,  /</k>", "A screenful up or down"],
        ["A letter or digit", "Jump to the next card starting with it"],
        ["<k>Space</k>", "Show all cards, then those on the SD card, then those not on it"],
        ["<k>Enter</k>", "Open the card"],
    ], [80, W - 80])
    s += screens([("cards_list_on_sd", "Space: only cards on the SD card"),
                  ("cards_list_jump", "A letter jumps to a card")])
    s += [P("The page's title says which cards are showing, and how many: <m>All cards 148</m>, "
            "<m>On SD card 3</m>, <m>Not on SD 137</m>.")]
    s += h2("A card's page")
    s += screens([("cards_card", "A card: its maker, version and firmware"),
                  ("cards_about", "About this card")])
    s += [P("A card's page shows who made it, its version and what it does, then its firmware "
            "with sizes. <k>Enter</k> on a firmware starts writing it. <m>About this card</m> "
            "opens its longer description.")]
    s += screens([("cards_card_16mb", "This one needs a 16MB card"),
                  ("cards_card_not_on_sd", "Not on the SD card: Enter fetches it")])
    s += [P("A firmware that needs a 16MB card says so, here and again before it's written. "
            "<k>Enter</k> on one that isn't on the SD card offers to fetch it over WiFi first.")]
    s += [P("The catalogue's words are shown in the board's plain font, so accents and curly "
            "quotes become their nearest plain letters. The firmware belongs to its makers, under "
            "the licences the catalogue lists.", "dim")]

    # ---- Files
    s += chapter("FILES", "Your own files",
                 "Any firmware for the Workshop Computer, as a .uf2 file, can be written from the "
                 "SD card.")
    s += screens([("cards_files", "Files: your own .uf2 files"),
                  ("cards_files_empty", "Nothing in wscards/local yet")])
    s += [P("Put <m>.uf2</m> files in <m>wscards/local</m> on the SD card. They show on the Files "
            "page with their sizes. <k>Enter</k> on one starts writing it, as for a catalogue "
            "card, and <k>R</k> looks at the folder again.")]

    # ---- Computer
    s += chapter("COMP", "The Computer page",
                 "What's plugged in, and what's on the card in its slot.")
    s += screens([("cards_computer_ready", "A Computer waiting for a card"),
                  ("cards_help", "How to connect")])
    s += table([
        ["Row", "What it does"],
        ["Computer", "<m>not connected</m>, <m>ready for a card</m> in green, or another USB "
         "device's ID in amber"],
        ["How to connect", "The steps for getting a Computer to wait for a card"],
        ["What's in the slot?", "Names the card in the Computer's slot"],
        ["Restart Computer", "Starts the card in the Computer, after a confirm"],
    ], [80, W - 80])
    s += h2("What's in the slot?")
    s += screens([("cards_slot_known", "A card from the catalogue"),
                  ("cards_slot_unlisted", "A firmware the catalogue doesn't know")])
    s += [P("With a Computer waiting for a card and a card in its slot, this reads the start of "
            "the card and looks it up in the catalogue's fingerprints. Reading changes nothing on "
            "the card.")]
    s += [P("It says so when the card holds something the site doesn't list, such as your own "
            "build or an older version, and when nothing came back but empty space, which is how "
            "both a blank card and an empty slot read.")]

    # ---- Network
    s += chapter("NET", "WiFi",
                 "With WiFi the Cardputer needs no computer at all: it fetches the catalogue "
                 "itself, and each firmware the first time it's wanted.")
    s += screens([("cards_net_joined", "Network, joined"),
                  ("cards_net_networks", "Join a network: strongest first")])
    s += bullets([
        "<b>Join a network</b> lists what's in range, strongest first. Pick one and type its "
        "password; <k>Shift</k> gives the symbols on the keycaps. A network that has worked is "
        "remembered, and joined again by itself when something needs the internet.",
        "<b>Update the catalogue</b> asks the Workshop Computer site for a newer catalogue and "
        "fetches it if there is one. When nothing has changed it says so in a moment.",
        "<b>Fetching a firmware:</b> <k>Enter</k> on a firmware that isn't on the SD card asks to "
        "fetch it. It's checked against the catalogue as it arrives and kept only if it matches.",
        "<b>Turn WiFi off</b> shows while it's on.",
    ])
    s += screens([("cards_net_password", "The password, shown as it's typed"),
                  ("cards_net_updated", "Update the catalogue")])
    s += [P("WiFi is off until something asks for it, and turns off by itself while a card is "
            "written. The <k>`</k> key cancels typing, so a password with a backtick or a "
            "<m>~</m> in it can't be typed.")]

    # ---- SD card
    s += chapter("SD", "The SD card",
                 "The catalogue, its firmware and your own files live on the SD card, in "
                 "wscards.")
    s += code("""
/wscards/cards.json         the catalogue, as downloaded
/wscards/fingerprints.json  for naming the card in the slot
/wscards/index.txt          made by the Cardputer from cards.json
/wscards/uf2/               the catalogue's firmware, named by hash
/wscards/local/             your own .uf2 files
""")
    s += [P("With WiFi, Update the catalogue fills the card, and each firmware arrives the first "
            "time it's written. Without WiFi, the firmware repo has a script that fills the card "
            "from a computer, about 130MB with every firmware. From its <m>host/</m> folder:")]
    s += code("python3 tools/fetch_cards.py /Volumes/SDCARD")
    s += [P("<m>--no-firmware</m> takes the catalogue alone, and <m>--only \"simple midi\"</m> "
            "takes matching cards.")]
    s += screens([("cards_missing", "No SD card catalogue yet"),
                  ("cards_building", "Reading a new catalogue")])

    # ---- System
    s += chapter("SYS", "System", "The board's own settings, and the way to Bay Mud.")
    s += screens([("cards_system", "System"),
                  ("cards_system_two_firmwares", "With Bay Mud on the board")])
    s += table([
        ["Row", "What it does"],
        ["Brightness", "The screen's brightness"],
        ["Press any key", "Whether the splash waits for a key"],
        ["SD card", "<k>Enter</k> runs a write and read test"],
        ["Battery", "Charge and voltage"],
        ["Memory, Biggest block", "Free memory, for when something goes wrong"],
        ["Back to Bay Mud", "Restarts into Bay Mud, when it's on the board"],
        ["Flash mode", "Restarts into the flasher"],
        ["Firmware", "This firmware's version"],
    ], [80, W - 80])
    s += h2("Bay Mud on the same board")
    s += [P("Bay Mud, the synth, sequencer and LFO firmware, can be on the board too, and each "
            "restarts into the other. Here, <k>Fn+`</k> or <b>Back to Bay Mud</b> asks, then "
            "restarts into it, in the mode it was last in. The board stays in whichever it "
            "was in across power-off, and neither touches the other's settings or files.")]
    s += [P("<b>Hold <k>`</k> while powering on</b> to go straight to Bay Mud, before the SD "
            "card, WiFi or USB start. It works even when Workshop Cardputer can't get through "
            "starting up. With Bay Mud not on the board, none of these show.")]
    s += h2("Updating the firmware")
    s += update_steps("Workshop Cardputer", "cards")

    # ---- Quick reference
    s += chapter("REF", "Quick reference")
    s += table([
        ["Everywhere", ""],
        ["<k>Tab</k>", "Next page"],
        ["<k>`</k> or <k>Del</k>", "Back"],
        ["<k>Fn+`</k>", "Bay Mud, when it's on the board"],
        ["<k>Fn+b</k>", "Restart into the flasher"],
        ["<k>`</k> at power-on", "Straight to Bay Mud"],
    ], [80, W - 80])
    s += table([
        ["Cards and Files", ""],
        ["<k>,  /</k>", "A screenful up or down"],
        ["A letter", "Jump to a card"],
        ["<k>Space</k>", "All cards, on the SD card, not on it"],
        ["<k>Enter</k>", "Open a card, or write a firmware"],
        ["<k>R</k>", "Look at the Files folder again"],
    ], [80, W - 80])
    s += table([
        ["Writing a card", ""],
        ["1", "Enter on a firmware"],
        ["2, 3", "Card out of the Computer, tap reset"],
        ["4", "Plug the Computer in"],
        ["5", "Computer found: card in, no reset"],
        ["6", "<k>Enter</k>, then Yes"],
    ], [80, W - 80])
    return s
