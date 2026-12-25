"""What the manuals say: Bay Mud's, Workshop Cardputer's, Sistra Cardputer's and Clackputer's, as
lists of blocks.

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


def sd_tool(section, intro):
    # One of the SD card page's tools ("baymud", "sistra" or "workshop"), working, in the
    # web manual. The PDF leaves it out, so the text around it has to say where the page is.
    return [("sdtool", section, intro)]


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
        ["<k>Fn+h</k>", "A QR code that opens this manual on your phone"],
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
        ["<m>7 Mod</m>", "Two LFOs and four routes from LFOs, tilt, shake, velocity, key, mod "
         "wheel or pressure to pitch, filter, level and more. <k>Enter</k> on Tilt levels the "
         "board"],
        ["<m>8 System</m>", "Settings shared by every mode"],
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
    s += [P("<b>Drive and grit.</b> Two more effects come first: <b>Drive</b> saturates the sound, "
            "and <b>Grit</b> crushes it to fewer samples and fewer bits. Set them in the web "
            "preset editor; on the board, a route on the Mod page can move Drive, from tilt or "
            "an LFO.")]
    s += screens([("synth_sound", "Sound: macros and effects"),
                  ("synth_save_as", "Save as new asks for a name")])
    s += h2("Saving")
    s += bullets([
        "<b>Save as new</b> asks for a name and takes the first free user slot.",
        "On a user preset, <b>Save</b> overwrites it and <b>Delete</b> removes it.",
        "<b>Revert</b> goes back to the saved sound.",
    ])
    s += h2("Presets from the web editor")
    s += [P("The preset editor on the website, under <b>Presets</b>, changes every setting of a "
            "sound, not only the macros: the engine, both envelopes, the filter, vibrato, FM and "
            "the effects, with one sound for every string or a different one on each. It plays "
            "through the board's own synth in the browser, from the computer's keys or a MIDI "
            "keyboard or guitar.")]
    s += bullets([
        "Save it to the SD card from the editor. It goes in <m>/baymud/presets</m>.",
        "On Sound, or at the end of the preset list, <b>Import from SD card</b> lists them. "
        "Importing one makes it a user preset and plays it; one with the same name is "
        "replaced. Its macros start where they change nothing.",
        "<b>Export to SD card</b> on Sound writes the sound as you hear it, macros and all, so "
        "it can be opened in the editor.",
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
         "size, mute, solo, arp and MIDI effects. <k>Enter</k> on Modulators opens the track's "
         "four CC modulators: LFOs, envelopes or the board's motion"],
        ["<m>4 Mixer</m>", "The 8 tracks side by side: each synth track's level, and every "
         "track's mute and solo"],
        ["<m>5 Project</m>", "Tempo, swing, clock, the synth's effects, pattern length, copying "
         "and clearing patterns, 8 save slots, and projects on the SD card"],
        ["<m>6 System</m>", "Settings shared by every mode"],
    ], [66, W - 66])
    s += [P("<k>Space</k> starts and stops on every page. On Patterns, <k>m</k> mutes the track, "
            "<k>s</k> solos it, <k>c</k> copies the pattern to the next one, <k>t</k> taps the "
            "tempo, <k>r</k> arms recording, and <k>Enter</k> opens Steps.")]
    s += h2("Mute, solo and the Mixer")
    s += screens([("seq_patterns_solo", "Two tracks soloed, and swing at 62%"),
                  ("seq_mixer", "Mixer: synth tracks' levels; MIDI tracks are greyed out")])
    s += [P("While any track is soloed, only soloed tracks play, and the others are dimmed. "
            "Several can be soloed at once, and mute wins over solo. A track that isn't playing "
            "sends nothing from its modulators either. On Patterns a soloed track shows a blue "
            "<m>S</m>, and a muted one an orange <m>M</m>.")]
    s += [P("On the <b>Mixer</b>, left and right or <k>1</k> to <k>8</k> pick a track, "
            "<k>-</k> and <k>=</k> change a synth track's level, and <k>m</k> and <k>s</k> mute "
            "and solo. A MIDI track's fader is greyed out: its level is set on the gear.")]
    s += h2("Swing and copying patterns")
    s += [P("<b>Swing</b>, on Project, runs from Off (50%) to 75%. Every second step of each "
            "track plays later, by up to half a step at 75%; about 66% is a triplet shuffle. "
            "Arps and ratchets move with their step.")]
    s += [P("<k>c</k> on Patterns copies the pattern to the next one, and <b>Copy pattern to</b> "
            "on Project to any pattern. A copy takes every track's steps and lengths and the "
            "pattern's length. Copying over a pattern with steps asks first.")]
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
        "<b>Sound</b> is one of the 16 factory presets, then the user presets by name. Picking "
        "a user preset copies its sound into the project, so the project keeps it even if the "
        "preset changes or goes. A preset with a different sound per string plays its first "
        "string's sound here.",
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
            "as <b>Synth FX</b> on Project, factory or user.")]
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
    s += [P("<b>Save to SD card</b> asks for a name and saves the project to "
            "<m>/baymud/projects</m> on the card, as <m>name.mud</m>, to keep, back up or share. "
            "<b>Open from SD card</b> lists them; <k>Enter</k> opens one after a yes. The SD card "
            "page puts a demo project there, <m>Bay Mud demo</m>, played by the internal synth. "
            "A project names synth profiles by number, so one that uses profiles plays them as "
            "the board opening it numbers its own.")]
    s += screens([("seq_project_sd", "Open from SD card: the projects on the card")])
    s += screens([("seq_patterns_queued_rec", "A queued pattern, and recording armed")])

    # ---- LFO
    s += chapter("LFO", "LFO",
                 "16 slots, each sending an LFO or an envelope to one CC on its own channel. "
                 "There's no internal synth in this mode: it's all for your gear.")
    s += big_screen("lfo_slots", "Slots: each slot's CC, channel and live value")
    s += table([
        ["Page", "What's on it"],
        ["<m>1 Slots</m>", "The 16 slots, 8 at a time. Up and down pick a slot, left and right "
         "switch eights, <k>Enter</k> edits, <k>m</k> turns a slot off or back on, <k>s</k> "
         "solos it, <k>Del</k> clears it, <k>l</k> loads a setup"],
        ["<m>2 Edit</m>", "The slot's source, device, channel, CC, polarity and range, then the "
         "LFO or envelope"],
        ["<m>3 Scope</m>", "The slot's value over the last 6 seconds"],
        ["<m>4 Clock</m>", "Tempo, clock source, sending clock, and which notes fire "
         "envelopes"],
        ["<m>5 Project</m>", "Save to the SD card, open from it, or reset every slot"],
        ["<m>6 System</m>", "Settings shared by every mode"],
    ], [66, W - 66])
    s += [P("<k>Space</k> starts and stops, <k>t</k> taps the tempo, and <k>-</k> and <k>=</k> "
            "change it on Slots. On the internal clock the LFOs start moving as soon as the mode "
            "starts.")]
    s += [P("A slot <k>m</k> turns back on is the LFO, envelope or motion slot it was. After a "
            "restart, a reset or opening a project, it comes on as an LFO. <k>Del</k> asks first, then empties "
            "the slot, its device included.")]
    s += h2("Solo and polarity")
    s += screens([("lfo_slots_solo", "Slots 2 and 4 soloed"),
                  ("lfo_edit_bipolar", "A bipolar slot: centre and depth")])
    s += [P("<k>s</k> solos a slot. While any slot is soloed only soloed slots send, and the "
            "others are dimmed. Several can be soloed at once; a soloed slot's number is on a "
            "blue block.")]
    s += [P("<b>Polarity</b> on Edit is <m>Unipolar</m>, sweeping from Low to High, or "
            "<m>Bipolar</m>, swinging either side of a <b>Centre</b> by a <b>Depth</b>: centre 64 "
            "and depth 20 goes from 44 to 84, and past 0 or 127 it flattens. A negative depth "
            "turns it upside down. Switching keeps the same sweep, so only the way it's set "
            "changes.")]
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
            "<m>Each bar</m> once a bar with no notes needed, and <m>Each shake</m> on every "
            "shake of the board. Times run from 0 to 4 bars; "
            "<b>One shot</b> runs through decay and release however short the note.")]
    s += h2("Motion")
    s += screens([("lfo_edit_motion", "Edit: a slot moved by tilting the board")], cols=2)
    s += [P("A <m>Motion</m> slot sends the board's tilt, left to right or towards and away from "
            "you, or how hard it's shaken, from Low to High with level in the middle. It runs "
            "whether or not the clock does, and only sends when the value changes. <k>Enter</k> "
            "on Motion on the System page takes the way you hold the board as level.")]
    s += h2("Clock and CC rate")
    s += screens([("lfo_clock", "Clock")], cols=2)
    s += [P("On the internal clock, <b>Send clock</b> sends MIDI clock and Start/Stop so other "
            "gear follows. On an external clock, start, stop and tempo come in over USB or DIN, "
            "and nothing is sent back.")]
    s += [P("<b>CC rate</b> is on the System page, for the Sequencer's modulators too. "
            "<m>Normal</m> sends at most 4 CCs every 2 ticks across all slots, about "
            "384 a second at 120 BPM, which a DIN cable handles easily. <m>Fast</m> doubles it, "
            "for USB only. Only changed values are sent, so slow LFOs barely use any.")]
    s += h2("Saving projects")
    s += screens([("lfo_project", "Project"),
                  ("lfo_project_sd", "Open from SD card: the projects on the card")])
    s += [P("The slots in use are kept in flash and saved 5 seconds after your last edit, so they "
            "survive a restart. <b>Save to SD card</b> asks for a name and saves the whole rig to "
            "<m>/baymud/lfos</m> on the card, as <m>name.lfo</m>: the 16 slots and their devices, "
            "the tempo, the clock source, <b>Notes from</b> and <b>Send clock</b>. <b>Open from SD "
            "card</b> lists them; <k>Enter</k> opens one after a yes. <b>Reset all slots</b> starts "
            "a new rig at the same tempo.")]
    s += [P("A project finds its devices by name. A slot whose device isn't on this card goes to "
            "MIDI out with the same CC, and a message says how many there are. A slot that was "
            "<font color=\"#FF5A55\">blocked</font> turns Off instead, "
            "and sends nothing until it gets another CC or device. Blocked slots stay blocked when "
            "the board starts without the card, too.")]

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
/baymud/projects/         sequencer projects, one .mud each
/baymud/lfos/             LFO projects, one .lfo each
""")
    s += [P("The SD card page at <m>cardputer.philmill.dev/sd</m>, in Chrome or Edge, fills "
            "<m>/midi</m> from a card reader: the charts that come with Bay Mud and their setups, "
            "and any other chart from pencilresearch/midi, checked against the 32 the board "
            "reads. The firmware repo's <m>midi/</m> folder can also be copied to the card as it "
            "is. Files are read at start-up; a mistake in one is listed on the splash with its "
            "file and line, and the rest still load.")]
    s += sd_tool("baymud", "With the SD card in this computer's card reader, in Chrome or Edge, "
                 "this copies charts to it: the ready-made ones with their setups, and any other "
                 "from pencilresearch/midi. It also copies the Sequencer's demo project.")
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
        ["CC rate", "Normal, or Fast for USB only: how many CCs the Sequencer's and LFO mode's "
         "modulators may send"],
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
        ["<k>Fn+h</k>", "This manual's QR code"],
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
        ["<k>m</k>", "Turn the slot off, or back on, on Slots"],
        ["<k>Del</k>", "Clear the slot, on Slots"],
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
                 "card in a Computer's slot. It runs on the Cardputer-ADV and on the original "
                 "Cardputer.")
    s += table([
        ["Page", "What's on it"],
        ["<m>Cards</m>", "The catalogue: every program card, who made it and what it does. "
         "<k>Enter</k> opens a card"],
        ["<m>Files</m>", "Your own <m>.uf2</m> files, from the SD card"],
        ["<m>Computer</m>", "Whether a Computer is connected and ready, how to connect one, which "
         "card is in its slot, and restarting it"],
        ["<m>Network</m>", "WiFi: joining a network, updating the catalogue, turning it off"],
        ["<m>System</m>", "Brightness, the SD card, battery, memory, Bay Mud and the flasher"],
        ["<m>8mu</m>", "Editing a Music Thing Modular 8mu's current bank and options"],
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
        ["<k>Fn+h</k>", "A QR code that opens this manual on your phone"],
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
        ["<m>4</m> and a star", "You've given it four stars"],
    ], [80, W - 80])
    s += table([
        ["Key", "On Cards"],
        ["<k>;  .</k>", "Up and down"],
        ["<k>,  /</k>", "A screenful up or down"],
        ["A letter or digit", "Jump to the next card starting with it"],
        ["<k>Space</k>", "Show all cards, then those on the SD card, then those not on it, "
                         "then those you've given stars"],
        ["<k>=</k> <k>-</k>", "Sort A to Z by title, the most recently updated first, or the "
                              "most stars first"],
        ["<k>Enter</k>", "Open the card"],
    ], [80, W - 80])
    s += screens([("cards_list_on_sd", "Space: only cards on the SD card"),
                  ("cards_list_jump", "A letter jumps to a card")])
    s += [P("The page's title says which cards are showing, and how many: <m>All cards 148</m>, "
            "<m>On SD card 3</m>, <m>Not on SD 137</m>, <m>Rated 12</m>. Cards are listed A to Z "
            "by title; <k>=</k> lists the ones most recently updated on the Workshop Computer "
            "site first, then the ones with the most stars first, then goes back to A to Z. "
            "<k>-</k> steps the other way.")]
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
    s += h2("Stars and notes")
    s += screens([("cards_card_score", "Four stars for Amber Drift"),
                  ("cards_list_rated", "Space: only the cards with stars")])
    s += [P("Under a card's firmware, <m>Score</m> shows the stars you've given it, to keep "
            "track of the cards you've tried and what you thought of them. They're yours alone: "
            "they stay on the SD card.")]
    s += table([
        ["Key", "On a card's page"],
        ["<k>1</k> to <k>5</k>", "Give the card that many stars"],
        ["<k>0</k>", "Take its stars away"],
        ["<k>=</k> <k>-</k> or <k>Enter</k>", "On the Score row: one more or one fewer"],
    ], [80, W - 80])
    s += screens([("cards_notes", "A note on Amber Drift"),
                  ("cards_notes_edit", "Editing it")])
    s += [P("<m>Notes</m> holds a note of your own on the card: reminders, settings that "
            "worked, what to try next. A card with no note opens ready to type. Otherwise "
            "<k>Enter</k> starts editing.")]
    s += table([
        ["Key", "Editing a note"],
        ["Any key", "Types it, with <k>Shift</k> for capitals and the symbols on the keycaps"],
        ["<k>Fn</k> <k>;  .  ,  /</k>", "Move the cursor up, down, left and right"],
        ["<k>Enter</k>", "A new line"],
        ["<k>Del</k>", "Rub out"],
        ["<k>`</k>", "Finish, and say whether to save"],
    ], [80, W - 80])
    s += [P("While a note is being edited, <k>Tab</k> and the <k>Fn</k> shortcuts wait until "
            "it's finished, so nothing typed is lost. Saving a note with nothing in it deletes "
            "it. Notes are plain text files on the SD card, so a longer one is easier to write "
            "on a computer (see <m>The SD card</m>). The board shows accented letters and curly "
            "quotes as their nearest plain ones, and up to 4096 characters; a longer note shows "
            "its start and can only be changed on a computer.")]
    s += h2("Panel controls")
    s += screens([("cards_panel", "What the knobs, switch and jacks do"),
                  ("cards_panel_down", "Space: the switch held Down")])
    s += [P("<m>Panel controls</m> shows what the card does with the Computer's panel, as its "
            "maker describes it: the knobs, the switch, the jacks in and out, and the LEDs, in "
            "the order they are on the panel. A jack used as something its name doesn't say, "
            "such as an audio input taking CV, says so.")]
    s += table([
        ["Key", "On Panel controls"],
        ["<k>;  .</k>", "A line up or down"],
        ["<k>,  /</k>", "A screenful up or down"],
        ["<k>Space</k>", "The next view: the switch Up, Middle or Down, or the card's own layouts"],
    ], [80, W - 80])
    s += [P("Where the switch changes what the knobs do, each position has its own view, and "
            "the page opens on the one the card's site page shows first. The line under the "
            "card's name says which view it is.")]
    s += screens([("cards_readme", "A README in place of the panel"),
                  ("cards_readme_missing_wifi", "Not on the SD card: Enter fetches it")])
    s += [P("A few cards don't describe their panel. Their row says <m>README</m> instead, and "
            "shows the card's README as plain text, without its pictures and videos. "
            "<k>Enter</k> fetches a README that isn't on the SD card yet over WiFi, and "
            "<k>r</k> fetches it again.")]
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

    # ---- 8mu
    s += chapter("8MU", "The 8mu",
                 "The 8mu page edits a Music Thing Modular 8mu over the same USB-C port. It "
                 "changes the bank the 8mu is on, and the settings that apply to the whole "
                 "device.")
    s += screens([("cards_8mu", "The 8mu page, on bank 8"),
                  ("cards_8mu_controls", "Its faders and motion axes")])
    s += table([
        ["Row", "What it does"],
        ["Bank", "Left and right, or Enter, choose a bank. The 8mu changes to it at once"],
        ["Status", "The version, and whether there are unsaved changes"],
        ["Faders & motion", "The 16 analogue controls, each with USB and TRS channel and CC"],
        ["Buttons", "The four buttons: channel, note or CC, and its two values"],
        ["Options", "LED flash, rotate 180 degrees, MIDI thru, and TRS type A or B"],
        ["Write to 8mu", "Sends the current bank and the options, then reads them back"],
        ["Monitor", "The last CC or note seen from each control and button"],
        ["Save all banks", "Reads all eight banks and keeps them on the SD card"],
        ["Load all banks", "Writes all eight banks back, checking each one"],
        ["Reload from 8mu", "Reads the current bank again, throwing away unsaved changes"],
    ], [90, W - 90])
    s += screens([("cards_8mu_control", "One control, for USB and TRS"),
                  ("cards_8mu_buttons", "The four buttons"),
                  ("cards_8mu_options", "The options for the whole device"),
                  ("cards_8mu_monitor", "The monitor, as the 8mu is played")])
    s += [P("On a control, <k>Enter</k> types a channel or CC and the arrows step it; Shift or "
            "Fn takes bigger steps. Channel 0 turns that output off. On a button, mode chooses "
            "between a note and a CC, and the two values are the note and velocity, or the CC "
            "and its value.")]
    s += [P("The 8mu sends and accepts one bank at a time. Writing sends the current bank, then "
            "asks for it back to check; the status says <m>Saved</m>, or tells you it didn't "
            "arrive. An 8mu v1 needs firmware 1.5.0 or newer. The Cardputer has one USB-C port, "
            "so the 8mu and a Workshop Computer take turns unless a hub works for both.")]
    s += [P("Save all banks steps through the banks, reads each, and keeps them in "
            "<m>8mu/backup.8mu</m> on the SD card. Load all banks writes each one back and "
            "checks it. Both take a few seconds and need the current changes written or "
            "reloaded first.")]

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
/wscards/panels.txt         the cards' panel controls, made with it
/wscards/readme/            READMEs of cards that don't describe their panel
/wscards/uf2/               the catalogue's firmware, named by hash
/wscards/local/             your own .uf2 files
/wscards/notes/<id>.txt     your note on each card
/wscards/scores.txt         the stars you've given cards
/8mu/backup.8mu            all eight banks of an 8mu, saved from its page
""")
    s += [P("With WiFi, Update the catalogue fills the card, and each firmware arrives the first "
            "time it's written. Without WiFi, fill the card from a computer with a card reader: "
            "the SD card page at <m>cardputer.philmill.dev/sd</m>, in Chrome or Edge, copies the "
            "catalogue and the cards you tick, each checked against its hash. The firmware repo "
            "also has a script for it, about 130MB with every firmware. From its <m>host/</m> "
            "folder:")]
    s += code("python3 tools/fetch_cards.py /Volumes/SDCARD")
    s += [P("<m>--no-firmware</m> takes the catalogue alone, and <m>--only \"simple midi\"</m> "
            "takes matching cards.")]
    s += [P("Your notes and stars are plain text, for reading, copying off or writing on any "
            "computer. A note is <m>notes/</m> and the card's id, as the catalogue gives it, with "
            "<m>.txt</m>: <m>notes/05_chord_blimey.txt</m>. <m>scores.txt</m> has a line for each "
            "card with stars: its id, a tab or a space, and a number from 1 to 5. A line "
            "starting with <m>#</m> is a comment. Neither the SD card page nor the script "
            "touches them.")]
    s += sd_tool("workshop", "With the SD card in this computer's card reader, in Chrome or Edge, "
                 "this copies the catalogue and the cards you tick to it, each checked against "
                 "its hash.")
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
        ["<k>Fn+h</k>", "This manual's QR code"],
        ["<k>`</k> at power-on", "Straight to Bay Mud"],
    ], [80, W - 80])
    s += table([
        ["Cards and Files", ""],
        ["<k>,  /</k>", "A screenful up or down"],
        ["A letter", "Jump to a card"],
        ["<k>Space</k>", "All cards, on the SD card, not on it"],
        ["<k>=</k>", "Sort cards A to Z, or newest first"],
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


# ---- Sistra Cardputer ----

def sistra():
    s = []

    # ---- Starting
    s += chapter("START", "Getting started",
                 "Sistra Cardputer is a sampler and step sequencer: sixteen tracks of samples from "
                 "the SD card or the built-in mic, played tight enough for drums and long enough "
                 "for drones, with locks on every step, a delay, a reverb, and MIDI.")
    s += table([
        ["Page", "What's on it"],
        ["<m>Patterns</m>", "All sixteen tracks at once: their steps, the playhead, mute and solo"],
        ["<m>Steps</m>", "One track's steps, each with its own velocity, length, chance, ratchet, "
         "nudge and locks"],
        ["<m>Sound</m>", "A track's sample and how it sounds: pitch, trim, loops, envelope, "
         "filter, sends, choke group"],
        ["<m>Samples</m>", "<m>/samples</m> on the SD card: load, listen, put on a track"],
        ["<m>Record</m>", "The built-in mic, or Sistra's own output, to a new sample"],
        ["<m>Mixer</m>", "Levels, mutes and solos, the delay, the reverb, the master, and drive "
         "and grit on the whole mix"],
        ["<m>Project</m>", "Tempo, swing, clock, MIDI, the chain, and saving and opening"],
        ["<m>System</m>", "Volume, brightness, the SD card, the sample pool, battery, the flasher"],
    ], [62, W - 62])
    s += h2("Power on")
    s += screens([("sistra_splash_waiting", "The splash, waiting for a key"),
                  ("sistra_patterns", "Then Patterns")])
    s += [P("Slide the side switch on. Sistra's logo comes in, a row of letters at a time, "
            "with rings rippling out in the colours of its records. Any key opens the Patterns "
            "page; the System page "
            "can turn the wait off. The project you had last opens with it, and any of its "
            "samples the board doesn't have yet load from the SD card, with a bar at the top.")]
    s += h2("Keys")
    s += table([
        ["Key", "What it does"],
        ["<k>;  .  ,  /</k>", "Up, down, left and right"],
        ["<k>-  =</k>", "Change the value. With <k>Shift</k> or <k>Fn</k>, a bigger step"],
        ["<k>Enter</k>", "Open, choose or switch"],
        ["<k>`</k> or <k>Del</k>", "Back"],
        ["<k>Tab</k>, <k>Shift+Tab</k>", "Next or previous page; <k>Fn+1</k> to <k>Fn+8</k> go "
         "straight to one"],
        ["<k>Space</k>", "Play and stop, on most pages"],
        ["<k>[  ]</k>", "Previous or next track, on Steps and Sound"],
        ["<k>Fn+x</k>", "Stop every sound"],
        ["<k>Fn+b</k>", "Restart into the flasher, after a confirm"],
        ["<k>Fn+h</k>", "A QR code that opens this manual on your phone"],
    ], [80, W - 80])
    s += h2("Getting sounds in")
    s += [P("Copy WAV files into a folder called <m>samples</m> on the SD card, in folders as you "
            "like. Any WAV works: any rate, mono or stereo, 16 or 24-bit or float. Then on the "
            "Samples page, pick a track first, find a sample, and press <k>Shift+Enter</k> to put "
            "it on that track.")]
    s += [P("Or convert them first, at <m>cardputer.philmill.dev/sd</m> in Chrome or Edge with "
            "the card in a card reader. It takes WAV, AIFF, FLAC, MP3, OGG and M4A, and writes "
            "16-bit mono at 32kHz, 24kHz or 16kHz, what the pool holds, resampled better than "
            "the board can. Set the Samples page to the same rate with <k>q</k>, and they load "
            "as they are (or, at 32kHz, coded as ADPCM). It can trim silence, normalise, and "
            "cut anything over 60 seconds.")]
    s += [P("The same page has a demo project: a beat made from public domain recordings, with "
            "kantele phrases and NASA's recording of Saturn under it. It puts the samples in "
            "<m>samples/demo</m> and the project in <m>sistra/projects</m>; on Project, "
            "<b>Open</b> lists it as <m>demo</m>.")]
    s += sd_tool("sistra", "With the SD card in this computer's card reader, in Chrome or Edge, "
                 "this converts sound files, or whole folders of them, into <m>/samples</m> on it, "
                 "or copies the demo.")

    # ---- Patterns
    s += chapter("PAT", "Patterns",
                 "Sixteen tracks in two columns. Each row is a track's sample and its steps, "
                 "sixteen at a time.")
    s += big_screen("sistra_patterns", "Playing: track 2 selected, track 5 muted")
    s += table([
        ["On the screen", "Means"],
        ["Blue", "A step that plays"],
        ["Amber", "A step with locks"],
        ["White", "Where the track is now"],
        ["The number lit", "The track just played"],
        ["Grey name", "Muted, or not soloed while another track is"],
        ["Yellow name", "Soloed"],
        ["A number after the steps", "Which sixteen of a longer track are showing"],
    ], [110, W - 110])
    s += table([
        ["Key", "On Patterns"],
        ["<k>;  .</k>", "Pick a track"],
        ["<k>,  /</k>", "The other column"],
        ["<k>Enter</k>", "The track's steps"],
        ["<k>-  =</k>", "The previous or next pattern, at the end of this one"],
        ["<k>m</k>, <k>s</k>", "Mute, solo"],
        ["<k>a</k>", "Play the track's sound"],
        ["<k>t</k>", "Tap the tempo"],
        ["<k>p</k>", "Pads"],
        ["<k>c</k>", "Copy this pattern to the next one"],
        ["<k>x</k>", "Clear the track's steps, after a confirm"],
    ], [80, W - 80])
    s += screens([("sistra_patterns_queued", "Pattern 3 is next: it starts at the end of this one"),
                  ("sistra_patterns_empty", "A new project")])
    s += [P("The bar along the top says whether it's playing, the pattern, the one queued after "
            "it or the chain, and the tempo. A pattern lasts as long as its longest track; a "
            "shorter track plays round again inside it.")]
    s += h2("Pads")
    s += screens([("sistra_pads", "Pads: the keyboard plays the sixteen tracks"),
                  ("sistra_pads_recording", "Recording onto steps")])
    s += [P("<k>p</k> opens Pads. The keys <k>1</k> to <k>8</k> play tracks 1 to 8, and <k>q</k> "
            "to <k>i</k> play 9 to 16, for as long as they're held. <k>Enter</k> switches "
            "recording: while it plays, each pad goes onto its track's nearest step. "
            "<k>Space</k> plays and stops, and <k>`</k> goes back.")]

    # ---- Steps
    s += chapter("STEP", "Steps",
                 "One track's steps, sixteen at a time, in two rows of eight.")
    s += big_screen("sistra_steps_hats", "The closed hat: a ratchet of 3 on step 14")
    s += [P("<k>Enter</k> switches the step under the cursor on or off. The bar up its left side "
            "is its velocity; <m>x3</m> is a ratchet, <m>&lt;</m> and <m>&gt;</m> a nudge, and an "
            "amber corner means it has locks. The line under the grid is the step's settings; "
            "the one picked is lit, and <k>-</k> and <k>=</k> change it.")]
    s += table([
        ["Key", "Picks"],
        ["<k>v</k>", "Velocity, 1 to 127"],
        ["<k>g</k>", "Length: how long it holds, from 1/8 of a step up to about 32 steps, for "
         "sounds that play while held"],
        ["<k>c</k>", "Chance that it plays, in percent"],
        ["<k>x</k>", "Ratchet: 1 to 4 hits in the step"],
        ["<k>n</k>", "Nudge: up to half a step early or late"],
        ["<k>l</k>", "A lock. <k>l</k> again moves to the next one; <k>d</k> clears it"],
        ["<k>k</k>", "The track's length, 1 to 64 steps"],
        ["<k>z</k>", "The track's step size, 1/64 to 1/4, with triplets"],
    ], [50, W - 50])
    s += table([
        ["Key", "On Steps"],
        ["<k>,  /</k>", "The step before or after"],
        ["<k>;  .</k>", "Eight steps back or on, and into the next sixteen"],
        ["<k>[  ]</k>", "The previous or next track"],
        ["<k>a</k>, <k>p</k>", "Play the track, Pads"],
    ], [80, W - 80])
    s += h2("Locks")
    s += screens([("sistra_steps_lock_cutoff", "A cutoff lock on step 9"),
                  ("sistra_steps_lock", "Pitch: the track's own, on this step")])
    s += [P("A lock changes one of the track's settings for one step, and only that step. With "
            "<k>l</k>, the line under the settings shows the lock picked and its value on this "
            "step: amber when the step has its own, grey when it's the track's. <k>-</k> and "
            "<k>=</k> lock it, starting from the track's own value.")]
    s += table([
        ["Lock", "Changes"],
        ["Pitch", "In semitones, up to four octaves either way"],
        ["Start", "Where in the sample it starts"],
        ["Cutoff, Reso", "The filter, when the track has one"],
        ["Level", "How loud"],
        ["Delay, Reverb", "The sends"],
        ["Sample", "A different sample, from those the project uses"],
        ["Reverse", "Backwards or forwards"],
    ], [80, W - 80])
    s += [P("A project holds 2,048 steps and 1,024 locks across all its patterns.", "dim")]
    s += h2("Lengths and timing")
    s += big_screen("sistra_steps_long_track", "A 32-step track: two pages of sixteen")
    s += [P("Each track has its own length and step size, so a 12-step track against a 16-step "
            "one drifts and comes round again. Swing, on the Project page, moves the second "
            "step of each pair later. Every hit, ratchet and nudge lands on the exact sample it "
            "belongs to, so drums stay tight.")]

    # ---- Sound
    s += chapter("SOUND", "Sound",
                 "What the selected track plays and how: its sample at the top, every setting "
                 "below.")
    s += big_screen("sistra_sound_pad", "A texture: start, end and a ping-pong loop marked")
    s += [P("The sample is drawn with its start and end in amber and the loop's start dotted; "
            "the part that plays is bright. <k>-</k> and <k>=</k> change the row picked, and "
            "<k>a</k> plays the track for as long as it's held. <k>Enter</k> on <m>Sample</m> "
            "opens the Samples page.")]
    s += table([
        ["Row", "What it does"],
        ["Sample", "The track's sample"],
        ["Pitch, Fine", "In semitones and cents"],
        ["Start, End", "The part of the sample that plays. Trimming here leaves the file alone"],
        ["Crop to Start-End", "Makes the trim a new sample: see below"],
        ["Loop", "Off, Forward, or Ping-pong. A looping sound plays while held"],
        ["Loop from", "Where the loop starts, between Start and End"],
        ["Direction", "Forwards or backwards"],
        ["Plays", "To the end, for hits; or while held, released when the step's length ends"],
        ["Attack, Decay, Sustain, Release", "The envelope. A decay of hold keeps it at full "
         "level"],
        ["Filter, Cutoff, Resonance", "Low-pass, high-pass or band-pass"],
        ["Level", "How loud, with the step's velocity"],
        ["Delay send, Reverb send", "How much goes to each"],
        ["Choke group", "Tracks in the same group cut each other off, like an open and closed "
         "hat"],
        ["Notes at once", "1 cuts the last note off; up to 4 let them ring together"],
        ["MIDI note", "The note that plays it on the drum channel"],
        ["LFO to", "What the LFO moves: pitch, cutoff, level, or the start of each hit. Then "
         "its shape, its rate (1/16 to 8 bars with the tempo, or 0.1 to 16Hz), whether it "
         "restarts with each hit or each shake of the board, and its depth"],
        ["Filter env", "Starts the cutoff up to 4 octaves away and falls back over its decay"],
        ["Velocity to cutoff", "Harder hits open the filter, or close it below 0"],
        ["Tilt X to, Tilt Y to", "Tilting the board moves any of the LFO's targets"],
    ], [100, W - 100])
    s += screens([("sistra_sound", "A kick, as it came"),
                  ("sistra_sound_filter", "Further down: the filter and sends")])
    s += h2("Modulation")
    s += screens([("sistra_sound_mod", "A pad: an LFO on its cutoff, a filter envelope and tilt")],
                 cols=2)
    s += [P("A free LFO is the track's, shared by all its hits and started with the pattern; one "
            "that restarts with each hit runs its own. Steps can lock the LFO's depth and the "
            "filter envelope, as any other setting. Tilt goes from -1 to 1 over 40 degrees "
            "either side of level; <k>Enter</k> on Motion on the System page takes the way you "
            "hold the board as level. On the Project page, <m>Shake plays</m> picks a track a "
            "shake stutters, 1 to 8 times a sixteenth apart.")]
    s += h2("Trimming and cropping")
    s += screens([("sistra_sound_trim", "Moving Start, zoomed in x16: at 0.065s"),
                  ("sistra_sound_crop", "Crop asks first")])
    s += table([
        ["Key", "On Start, End and Loop from"],
        ["<k>-  =</k>", "5 milliseconds"],
        ["<k>Shift</k> with <k>-  =</k>", "1/64 of the sample"],
        ["<k>Fn</k> with <k>-  =</k>", "1/8 of the sample"],
        ["<k>0</k> to <k>9</k>", "Straight to 0%, 10% ... 90%"],
        ["<k>z</k>", "Zoom in around the marker: x4, x16, x64, then the whole sample again"],
    ], [100, W - 100])
    s += [P("Zoomed in, the marker stays in the middle, and its time is in the corner, so a drum "
            "hit can be trimmed to the sample. The zoom stays as you move between Start, End and "
            "Loop from, so each is seen the same way.")]
    s += [P("<m>Crop to Start-End</m> makes the trim permanent without touching your file. It "
            "writes the part between Start and End to a new WAV beside the original, named "
            "like <m>kick deep crop.wav</m>, loads it, puts it on the track and resets Start, "
            "End and the loop. The uncut sample leaves the project if no other track or lock "
            "plays it, and the pool when the space is next needed.")]

    # ---- Samples
    s += chapter("SAMP", "Samples",
                 "The samples folder on the SD card, and the pool in the board's flash where "
                 "samples play from.")
    s += big_screen("sistra_samples_drums", "Drums: a green dot is in the pool, amber is playing")
    s += [P("Folders come first. <k>Enter</k> on a folder opens it and <k>`</k> goes back up. "
            "<k>Enter</k> on a sample loads it into the pool, if it isn't there yet, and plays "
            "it. <k>Shift+Enter</k> puts it on the selected track. <k>Space</k> stops it.")]
    s += table([
        ["Key", "On Samples"],
        ["<k>Enter</k>", "Open a folder, or load and play a sample"],
        ["<k>Shift+Enter</k>", "Put the sample on the selected track"],
        ["<k>`</k>", "Up a folder"],
        ["<k>q</k>", "New loads at 32kHz, 24kHz, 16kHz or ADPCM, for more sound in the pool"],
        ["<k>r</k>", "Read the folder again"],
    ], [80, W - 80])
    s += h2("The pool")
    s += screens([("sistra_samples_loading", "Loading: the bar along the bottom"),
                  ("sistra_samples_half_rate", "q twice: new loads at 16kHz")])
    s += [P("Samples play from the board's own flash, not the SD card, so all sixteen tracks "
            "can play at once without a hiccup. The pool holds about 109 seconds at 32kHz, the "
            "best sound; 145 at 24kHz, which keeps everything up to 12kHz; or 218 at 16kHz, up "
            "to 8kHz, which dulls cymbals and hi-hats. <b>ADPCM</b> (<m>ADP</m> on the page) "
            "keeps 32kHz in a quarter of the room, for about 420 seconds, but adds a hiss you "
            "can hear on hi-hats and quiet tails: good for long pads, textures and loops. A "
            "sample can be up to a minute long. The bar along the bottom shows how full it is, "
            "and the seconds left at the rate <k>q</k> has picked: turn to ADP and they're "
            "four times as many. When it's full, a new sample pushes out the oldest ones the "
            "project isn't using.")]
    s += [P("Loading takes about a second per second of sound, and <b>the board goes quiet while "
            "it loads</b>: writing flash stops everything else for a moment. The pattern waits "
            "and carries on where it was.")]
    s += [P("When the pool is full, the samples loaded longest ago make room, except those the "
            "project uses. They load again from the card if a project needs them. Playing "
            "doesn't wear the flash; loading does, a little, and spread evenly. Filling the "
            "whole pool ten times a day, every day, would take decades to wear it out.", "dim")]

    # ---- Record
    s += chapter("REC", "Recording",
                 "The built-in mic, or Sistra's own output, to a new sample on the SD card.")
    s += big_screen("sistra_record_recording", "Recording the mic")
    s += table([
        ["Row", "What it does"],
        ["Record", "The mic, or the output: everything Sistra is playing, for resampling"],
        ["Mic gain", "0 to 30dB"],
        ["Starts", "At once, or on a sound: it waits until something's loud enough"],
    ], [80, W - 80])
    s += [P("<k>Enter</k> starts and stops. Watch the meter: it should get near the right "
            "without turning red. Recording the output starts the pattern with it. A recording "
            "stops by itself at a minute.")]
    s += screens([("sistra_record_waiting", "Waiting for a sound"),
                  ("sistra_record_saved", "Saved: Enter plays it")])
    s += [P("Each take is saved in <m>samples/rec</m> as <m>rec-001.wav</m> and on. Once it's "
            "saved, <k>Enter</k> plays it, <k>Shift+Enter</k> puts it on the selected track, "
            "and <k>r</k> records another. Trim it with Start and End on the Sound page.")]
    s += [P("The mic is next to the speaker. Use headphones to record the mic while something "
            "plays, or it records that too.", "dim")]

    # ---- Mixer
    s += chapter("MIX", "Mixer",
                 "Sixteen faders along the top, and the effects below.")
    s += screens([("sistra_mixer", "The faders: track 1's picked"),
                  ("sistra_mixer_fx", "Down into the effects")])
    s += [P("On the faders, <k>,</k> and <k>/</k> pick a track, <k>-</k> and <k>=</k> set its "
            "level, and <k>m</k> and <k>s</k> mute and solo it. Down goes into the effects.")]
    s += table([
        ["Row", "What it does"],
        ["Master", "The whole mix"],
        ["Delay time", "In steps of the tempo: 1/32 to 3/8, with dotted and triplet times"],
        ["Feedback", "How long the echoes go on"],
        ["Delay tone", "Dark to bright repeats"],
        ["Delay level", "How loud the echoes are"],
        ["Reverb size, decay, damping", "The room, its tail, and how dark it gets"],
        ["Reverb level", "How loud the reverb is"],
    ], [100, W - 100])
    s += [P("Each track sends to the delay and reverb by its own amounts, on the Sound page. "
            "Echoes go into the reverb too.")]

    # ---- Project
    s += chapter("PROJ", "Project",
                 "Tempo and feel, MIDI, the chain, and files.")
    s += screens([("sistra_project", "Project"),
                  ("sistra_project_open", "Open: saved projects")])
    s += table([
        ["Row", "What it does"],
        ["Tempo", "20 to 300 BPM. <k>Enter</k> or <k>t</k> taps it"],
        ["Swing", "50% is straight; 75% a hard shuffle"],
        ["Clock", "Its own, or MIDI in"],
        ["Drum channel", "The MIDI channel whose notes play tracks by their note"],
        ["Pattern", "The pattern playing, or next"],
        ["Chain", "<k>Enter</k> and type pattern numbers, like <m>1 1 2 3</m>: patterns in "
         "order, repeated as often as they're typed. Clearing it turns the chain off"],
        ["Copy pattern to", "Copies this pattern's steps, locks and lengths to another"],
        ["Clear pattern", "After a confirm"],
        ["Save, Save as", "To <m>sistra/projects</m> on the SD card"],
        ["Open", "A saved project"],
        ["New project", "After a confirm"],
    ], [80, W - 80])
    s += [P("You never lose work by switching off: a working copy is saved a few seconds after "
            "each change, and opens at start-up. Saving gives it a name of its own. Opening a "
            "project loads its samples from the card, if the pool doesn't have them.")]
    s += [P("A project knows its samples by their path in <m>samples</m>. Rename or move one on "
            "the card, and a project using it plays on from the pool, but can't load it again.",
            "dim")]

    # ---- MIDI
    s += chapter("MIDI", "MIDI",
                 "Over USB, as a MIDI device named Sistra Cardputer.")
    s += table([
        ["In", "Does"],
        ["Clock", "With Clock on MIDI in, sets the tempo and keeps time"],
        ["Start, Stop, Continue", "Start, stop and carry on, with Clock on MIDI in"],
        ["Notes on the drum channel", "Play the tracks: note 36 is track 1, 37 track 2, up to 51 "
         "for track 16, or each track's own MIDI note"],
        ["Notes on channel 1 to 16", "Play that track's sample at the note's pitch, middle C "
         "as it is"],
    ], [100, W - 100])
    s += [P("The drum channel is 10 unless the Project page says otherwise, and that channel "
            "only plays tracks by their notes. Nothing is sent out.", "dim")]

    # ---- System
    s += chapter("SYS", "System", "The board's own settings.")
    s += screens([("sistra_system", "System"),
                  ("sistra_system_pool", "The sample pool's row")])
    s += table([
        ["Row", "What it does"],
        ["Volume", "The output, speaker or headphones"],
        ["Brightness", "The screen"],
        ["Press any key", "Whether the splash waits for a key"],
        ["SD card", "<k>Enter</k> runs a write and read test"],
        ["Sample pool", "Samples in the pool, and seconds used of the total"],
        ["Battery, Memory", "Charge, and free memory"],
        ["Diagnostics", "CPU, voices, underruns, memory, for when something goes wrong"],
        ["Flash mode", "Restarts into the flasher"],
        ["Firmware", "This firmware's version"],
    ], [80, W - 80])
    s += h2("Updating the firmware")
    s += [P("The easiest way is the web flasher at <m>cardputer.philmill.dev</m>, in Chrome or Edge "
            "on a computer. Tick Sistra Cardputer, put the board in download mode, and flash."),
          *bullets([
              "<b>Download mode, on a running board:</b> plug it in and press <k>Fn+b</k>, or "
              "Flash mode on the System page, and confirm.",
              "<b>On a board that won't start:</b> switch it off and unplug it, hold the "
              "<m>G0</m> button and plug USB back in.",
          ]),
          P("<b>Sistra Cardputer has the board to itself.</b> Flashing it replaces Bay Mud and "
            "Workshop Cardputer, and Bay Mud's presets and projects in flash. Updating Sistra "
            "keeps its pool, settings and your SD card. Flashing Bay Mud back gives it a fresh "
            "start."),
          P("From the firmware repo, <m>pio run -e sistra -t upload</m> does the same.", "dim")]

    # ---- Quick reference
    s += chapter("REF", "Quick reference")
    s += table([
        ["Everywhere", ""],
        ["<k>Tab</k>, <k>Fn+1</k>-<k>8</k>", "Pages"],
        ["<k>Space</k>", "Play, stop"],
        ["<k>-  =</k>", "Change; with <k>Shift</k>, more"],
        ["<k>`</k>", "Back"],
        ["<k>Fn+x</k>", "Stop every sound"],
        ["<k>Fn+b</k>", "Flasher"],
        ["<k>Fn+h</k>", "This manual's QR code"],
    ], [80, W - 80])
    s += table([
        ["Patterns", ""],
        ["<k>-  =</k>", "Queue a pattern"],
        ["<k>m  s</k>", "Mute, solo"],
        ["<k>t</k>, <k>p</k>", "Tap, Pads"],
        ["<k>c</k>, <k>x</k>", "Copy pattern, clear track"],
    ], [80, W - 80])
    s += table([
        ["Steps", ""],
        ["<k>Enter</k>", "Step on or off"],
        ["<k>v g c x n</k>", "Velocity, length, chance, ratchet, nudge"],
        ["<k>l</k>, <k>d</k>", "Lock, clear lock"],
        ["<k>k</k>, <k>z</k>", "Track length, step size"],
        ["<k>[  ]</k>", "Track"],
    ], [80, W - 80])
    s += table([
        ["Samples and Record", ""],
        ["<k>Enter</k>", "Load and play, or record and stop"],
        ["<k>Shift+Enter</k>", "Onto the selected track"],
        ["<k>q</k>", "32kHz, 24kHz, 16kHz or ADPCM"],
    ], [80, W - 80])
    return s


# ---- Clackputer ----

def clackputer():
    s = []

    # ---- Starting
    s += chapter("START", "Getting started",
                 "Clackputer is a percussion instrument made of keys, buttons, knobs and latches: "
                 "55 recordings, played on the Cardputer's own keyboard. There's no step "
                 "sequencer. You play into eight loops and build them up as they go round.")
    s += table([
        ["Page", "What's on it"],
        ["<m>loops</m>", "All eight loops, as rings turning past a needle"],
        ["<m>loop</m>", "The selected loop's kit, effects, chance, direction, speed and length"],
        ["<m>mixer</m>", "Every loop's volume, its echo and reverb, and the master volume"],
        ["<m>master</m>", "Effects on everything, and what tilting and shaking do"],
        ["<m>song</m>", "Tempo, quantize, rolls, scale, MIDI, and saving and opening"],
        ["<m>System</m>", "Volume, brightness, battery, and the flasher"],
    ], [62, W - 62])
    s += h2("Power on")
    s += screens([("clack_splash_waiting", "The splash, waiting for a key"),
                  ("clack_loops_new", "Then loops, all empty")])
    s += [P("Slide the side switch on. The anchor presses down like a key and springs back. Any "
            "key opens the loops page; the System page can turn the wait off. What you were "
            "playing last is there again, stopped.")]
    s += h2("Your first loop")
    s += bullets([
        "Play some letters to hear what they do.",
        "Press <k>1</k>. The ring blinks, and says <m>arm</m>. Nothing is recorded yet.",
        "Play. Recording starts on your first hit.",
        "Press <k>1</k> again where the loop should come round. It plays straight away, and its "
        "length sets the tempo.",
        "Press <k>1</k> once more to play on top of it, and again to stop adding.",
        "Press <k>2</k> and do it all over with another loop.",
    ])
    s += h2("Keys everywhere")
    s += table([
        ["Key", "What it does"],
        ["<k>Tab</k>, <k>Shift+Tab</k>", "Next or previous page"],
        ["<k>;  .  ,  /</k>", "Up, down, left and right on the song, songs and System pages. On "
         "the others hold <k>Fn</k> with them"],
        ["<k>-  =</k>", "Change the value. With <k>Shift</k>, a bigger step"],
        ["<k>Enter</k>", "Open, choose or switch"],
        ["<k>Space</k>", "Start and stop"],
        ["<k>Fn+x</k>", "Stop every sound"],
        ["<k>Fn+h</k>", "A QR code that opens this manual on your phone"],
        ["<k>Fn+b</k>", "Restart into the flasher, after a confirm"],
    ], [80, W - 80])

    # ---- Pads
    s += chapter("PADS", "Playing the pads",
                 "The 26 letters are pads. Low sounds are on the bottom row, middling ones in the "
                 "middle and high ones on top.")
    s += [P("Each sound was recorded several times over, and each hit picks a different "
            "take from the last. A key going down plays the button being "
            "pressed, and coming up plays it being let go. <m>releases</m> on the loop page turns "
            "the second part off.")]
    s += h2("Kits")
    s += table([
        ["Kit", "Sounds like"],
        ["<m>best of</m>", "Some of everything, with drums' places in mind: thumps low, ticks high"],
        ["<m>thock</m>", "Deep, soft keyboards"],
        ["<m>tick</m>", "Mice, microswitches and small bright clicks"],
        ["<m>latch</m>", "Locks, toggles, a camera's latch"],
        ["<m>tonal</m>", "Buttons with a note in them"],
        ["<m>dice</m>", "A dice popper, and the odd ones out"],
    ], [62, W - 62])
    s += [P("<k>[</k> and <k>]</k> change the selected loop's kit. A loop remembers which pads you "
            "played, not their sounds, so changing its kit plays the same rhythm on other "
            "buttons.")]
    s += h2("Ways to hit a pad")
    s += table([
        ["Key", "What it does"],
        ["<k>Shift</k> + pad", "An accent: louder"],
        ["<k>Ctrl</k> + pad", "Rolls at 1/8 for as long as you hold it"],
        ["<k>Opt</k> + pad", "Rolls at 1/16"],
        ["<k>Alt</k> + pad", "Rolls at 1/32"],
        ["<k>\\</k>", "Pitched pads: the last sound you hit, up a scale across all the letters"],
    ], [80, W - 80])
    s += [P("<m>rolls</m> on the song page makes them triplets, and <m>scale</m> picks the pitched "
            "pads' scale. <m>humanize</m> varies each hit's level and pitch a little."),
          P("The sounds are from Josh Comeau's <m>button-sounds</m>, at "
            "<m>github.com/joshwcomeau/button-sounds</m>, under the MIT License.", "dim")]

    # ---- Loops
    s += chapter("LOOPS", "Loops",
                 "Each ring is a loop. Its marks are the hits, and they sound as they pass the "
                 "needle at the top.")
    s += big_screen("clack_loops_playing", "Five loops: 2 is muted, and 5 is selected")
    s += table([
        ["On the screen", "Means"],
        ["Square frame", "The selected loop, which the pads play through"],
        ["<m>arm</m>, blinking", "Recording starts on your next hit"],
        ["<m>rec</m>, a thick blinking ring", "Recording"],
        ["<m>dub</m>, a thick ring", "Playing, and adding what you play"],
        ["<m>mute</m>, dim", "Muted"],
        ["Number on a light block", "Soloed"],
        ["<m>off</m>, dim", "Silent while another loop is soloed"],
        ["<m>1/16</m>, <m>pitch</m> at the top", "Quantize is on, at that grid; the pads are "
         "pitched"],
    ], [120, W - 120])
    s += h2("One key a loop")
    s += [P("<k>1</k> to <k>8</k> each work a loop like a looper pedal. Pressing one also selects "
            "its loop.")]
    s += table([
        ["The loop is", "Its key"],
        ["Empty", "Arms it"],
        ["Armed", "Disarms it"],
        ["Recording", "Closes it, and plays it"],
        ["Playing", "Starts overdubbing"],
        ["Overdubbing", "Stops adding, and plays on"],
        ["Stopped", "Starts everything"],
    ], [80, W - 80])
    s += screens([("clack_loops_recording", "Recording the first loop"),
                  ("clack_loops_overdub", "Overdubbing loop 3")])
    s += table([
        ["Key", "On the loops page"],
        ["<k>Shift</k> + <k>1</k>-<k>8</k>", "Mute"],
        ["<k>Fn</k> + <k>1</k>-<k>8</k>", "Solo"],
        ["<k>Fn</k> + <k>,  /  ;  .</k>", "Select another loop, without recording"],
        ["<k>Del</k>", "Undo the last time round you added something"],
        ["<k>Fn+Del</k>", "Clear the loop. <k>Del</k> brings it back"],
        ["<k>-  =</k>", "The loop's volume"],
        ["<k>Enter</k>", "The loop's page"],
    ], [80, W - 80])
    s += h2("Length and tempo")
    s += [P("The first loop's length is taken as 1, 2, 4, 8 or more beats, whichever puts the "
            "tempo from 80 to 160 BPM. The loops after it are fitted to it: half as long, the "
            "same, twice or four times. Close one a little early or late and it still lands in "
            "time. A loop can be up to 64 beats long.")]
    s += [P("Set a loop's <m>length</m> to <m>free</m> on its page before you record it, and it "
            "keeps exactly the length you play, drifting against the others.")]
    s += [P("To choose the tempo first, turn on the metronome with <k>9</k>, and tap <k>0</k> in "
            "time. <m>bars to record</m> on the song page sets how long each loop is, whenever "
            "you close it.")]
    s += h2("Quantize")
    s += [P("<k>Fn+q</k> turns it on and off. While it's on, each hit you record is moved to the "
            "nearest step of the grid, which <m>grid</m> on the song page sets, from 1/4 to 1/32. "
            "What you recorded with it off stays as you played it. The first loop is quantized as "
            "you close it, since there's no grid until then.")]
    s += h2("Punch-ins")
    s += [P("Hold one of these on the loops page to bend everything that's playing, and let go to "
            "drop back in time.")]
    s += table([
        ["Hold", "What it does"],
        ["<k>,</k>", "Stutter: repeats the last moment"],
        ["<k>.</k>", "Tape stop"],
        ["<k>/</k>", "Reverse"],
        ["<k>;</k>", "Half speed"],
    ], [62, W - 62])
    s += screens([("clack_loops_punch", "Holding the tape stop"),
                  ("clack_loops_solo", "Loops 1 and 4 soloed")])

    # ---- Loop
    s += chapter("LOOP", "Loop",
                 "The selected loop's own settings. The letters still play, so you can hear a "
                 "change; <k>1</k> to <k>8</k> pick another loop. Move with <k>Fn</k> and the "
                 "arrows, and change with <k>-</k> and <k>=</k>.")
    s += screens([("clack_loop", "Loop 5, playing"),
                  ("clack_loop_effects", "A filter and the resonator")])
    s += table([
        ["Row", "What it does"],
        ["<m>volume</m>, <m>kit</m>", "As on the loops page"],
        ["<m>releases</m>", "Whether letting go of a key sounds"],
        ["<m>pitch</m>", "Two octaves down to two up"],
        ["<m>filter</m>, <m>cutoff</m>, <m>resonance</m>", "Low-pass, high-pass or band-pass"],
        ["<m>resonator</m>, <m>tuned to</m>, <m>ringing</m>", "A string that every hit plucks: how "
         "much of it, its note, and how long it rings"],
        ["<m>drive</m>, <m>grit</m>", "Saturation, and a crushed, low-rate sound"],
        ["<m>echo</m>, <m>reverb</m>", "How much goes to each"],
        ["<m>chance</m>", "How likely each hit is to play, each time round"],
        ["<m>direction</m>", "Forward, backward, or ping-pong: there and back"],
        ["<m>speed</m>", "Half, normal or double"],
        ["<m>length</m>", "Locked to the other loops, or free. Set it before recording"],
        ["<m>mute</m>, <m>solo</m>", "As on the loops page"],
        ["<m>reset these settings</m>", "Back to how they started, after a confirm. The hits "
         "stay"],
    ], [120, W - 120])

    # ---- Mixer
    s += chapter("MIX", "Mixer", "Eight faders, with each loop's meter beside it.")
    s += screens([("clack_mixer", "The faders"),
                  ("clack_mixer_sends", "Loop 4's echo")])
    s += [P("<k>1</k> to <k>8</k>, or <k>Fn</k> with left and right, pick a loop, and <k>-</k> and "
            "<k>=</k> set its volume. Down goes to that loop's echo and reverb, and the master "
            "volume.")]

    # ---- Master
    s += chapter("MASTER", "Master", "Effects on the whole mix.")
    s += screens([("clack_master", "Master")], 2)
    s += table([
        ["Row", "What it does"],
        ["<m>volume</m>", "The whole mix"],
        ["<m>sweep</m>", "One filter: down takes off the highs, up the lows"],
        ["<m>drive</m>, <m>grit</m>", "On everything"],
        ["<m>echo time</m>", "In steps of the tempo, 1/32 to 1/4"],
        ["<m>echo repeats</m>, <m>tone</m>, <m>level</m>", "How long it goes on, how bright, how "
         "loud"],
        ["<m>reverb size</m>, <m>decay</m>, <m>level</m>", "The room, its tail, how loud"],
        ["<m>punch-in size</m>", "How much the stutter repeats, 1/32 to 1/4"],
        ["<m>tilt moves</m>, <m>tilt depth</m>", "Tilting the board plays the sweep, drive, grit, "
         "echo or reverb"],
        ["<m>shake plays</m>", "A stutter, or eight pads picked at random"],
    ], [120, W - 120])

    # ---- Song
    s += chapter("SONG", "Song", "Tempo and feel, MIDI, and saving. On this page the letters don't "
                 "play, so the arrows work without <k>Fn</k>.")
    s += screens([("clack_song", "Song"), ("clack_songs", "Sixteen places for songs")])
    s += table([
        ["Row", "What it does"],
        ["<m>song</m>, <m>save</m>, <m>new song</m>", "The saved songs; save this one; start "
         "again"],
        ["<m>tempo</m>", "40 to 300 BPM. Loops follow it"],
        ["<m>tempo from</m>", "The first loop, set by hand, or MIDI clock"],
        ["<m>beats in a bar</m>", "For the metronome, and for bars"],
        ["<m>bars to record</m>", "With the tempo set first: 1 to 16, or whatever's nearest when "
         "you close the loop"],
        ["<m>metronome</m>", "<k>9</k> on the loops page"],
        ["<m>quantize</m>, <m>grid</m>", "<k>Fn+q</k>, and what it moves hits to"],
        ["<m>humanize</m>", "Small random changes to each hit"],
        ["<m>rolls</m>", "Straight or triplets"],
        ["<m>pitched pads</m>, <m>scale</m>", "<k>\\</k>, and the scale"],
        ["<m>send clock</m>, <m>notes out</m>, <m>notes in</m>", "See MIDI"],
    ], [120, W - 120])
    s += h2("Saving")
    s += table([
        ["Key", "On the songs page"],
        ["<k>Enter</k>", "Open a song, or save into an empty place"],
        ["<k>s</k>", "Save here"],
        ["<k>n</k>", "Rename the open song"],
        ["<k>Del</k>", "Delete, after a confirm"],
    ], [80, W - 80])
    s += [P("Songs are kept on the board, and don't need an SD card. The one you're working on "
            "saves itself a few seconds after the music stops, and is there at the next start. "
            "Saving while loops are playing asks to stop them first, because writing to the "
            "board's flash interrupts the sound.")]

    # ---- MIDI
    s += chapter("MIDI", "MIDI",
                 "Over USB, as a MIDI device. Each part has its own row on the song page.")
    s += screens([("clack_song_midi", "The MIDI rows")])
    s += table([
        ["Row", "Does"],
        ["<m>tempo from</m>: midi clock", "Follows clock, start and stop from other gear"],
        ["<m>send clock</m>", "Sends clock, start and stop"],
        ["<m>notes in</m>", "Notes 36 to 61 play the pads, low ones on the bottom row, into the "
         "selected loop"],
        ["<m>notes in channel</m>", "Any, or 1 to 16"],
        ["<m>notes out</m>", "Every hit, as the same notes, with loop 1 on channel 1 up to loop 8 "
         "on channel 8. Pitched hits go out as their pitch around middle C"],
    ], [120, W - 120])

    # ---- System
    s += chapter("SYS", "System", "The board's own settings.")
    s += screens([("clack_system", "System"), ("clack_system_end", "And its last rows")])
    s += table([
        ["Row", "What it does"],
        ["Volume", "The output, speaker or headphones"],
        ["Brightness", "The screen"],
        ["Press any key", "Whether the splash waits for a key"],
        ["Battery, Motion, Memory", "Charge, the motion sensor, and free memory"],
        ["Diagnostics", "CPU, voices, underruns, for when something goes wrong"],
        ["Flash mode", "Restarts into the flasher"],
        ["Firmware", "This firmware's version"],
        ["Sounds by", "Josh Comeau, who recorded them"],
    ], [100, W - 100])
    s += h2("Updating the firmware")
    s += [P("The easiest way is the web flasher at <m>cardputer.philmill.dev</m>, in Chrome or Edge "
            "on a computer. Tick Clackputer, put the board in download mode, and flash."),
          *bullets([
              "<b>Download mode, on a running board:</b> plug it in and press <k>Fn+b</k>, or "
              "Flash mode on the System page, and confirm.",
              "<b>On a board that won't start:</b> switch it off and unplug it, hold the "
              "<m>G0</m> button and plug USB back in.",
          ]),
          P("<b>Clackputer has the board to itself.</b> Flashing it replaces Bay Mud and Workshop "
            "Cardputer, or Sistra Cardputer and its samples. Bay Mud's presets and projects stay, "
            "and are there again if you flash it back. Updating Clackputer keeps your songs."),
          P("From the firmware repo, <m>pio run -e clack -t upload</m> does the same.", "dim")]

    # ---- Quick reference
    s += chapter("REF", "Quick reference")
    s += table([
        ["Loops", ""],
        ["<k>1</k>-<k>8</k>", "Arm, record, play, overdub"],
        ["<k>Shift</k>, <k>Fn</k> + <k>1</k>-<k>8</k>", "Mute, solo"],
        ["<k>Fn</k> + arrows", "Select"],
        ["<k>Space</k>", "Start, stop"],
        ["<k>Del</k>, <k>Fn+Del</k>", "Undo, clear"],
        ["<k>-  =</k>", "Volume"],
        ["<k>,  .  /  ;</k> held", "Stutter, tape stop, reverse, half speed"],
        ["<k>9</k>, <k>0</k>", "Metronome, tap tempo"],
        ["<k>Fn+q</k>", "Quantize"],
    ], [100, W - 100])
    s += table([
        ["Pads", ""],
        ["Letters", "Play"],
        ["<k>Shift</k>", "Accent"],
        ["<k>Ctrl  Opt  Alt</k>", "Roll at 1/8, 1/16, 1/32"],
        ["<k>[  ]</k>", "Kit"],
        ["<k>\\</k>", "Pitched"],
    ], [100, W - 100])
    s += table([
        ["Everywhere", ""],
        ["<k>Tab</k>", "Pages"],
        ["<k>Fn+x</k>", "Stop every sound"],
        ["<k>Fn+h</k>, <k>Fn+b</k>", "This manual's QR code, the flasher"],
    ], [100, W - 100])
    return s
