# Gallium

Gallium is a visual, node-based audio scripting instrument/effect plugin —
route signals through nodes (oscillators, math, filters, samplers, ...) to
build custom synthesis and audio-processing patches, with live MIDI able to
drive anything in the graph. It's a from-scratch rebuild of an earlier
prototype called Dawdle, this time as a proper JUCE plugin instead of a
standalone raw-WASAPI app, so it can actually live inside a DAW.

This is an early-stage template: the graph engine, the node canvas
(spawn nodes, wire connections, pan/zoom), and every node type's own DSP
are all real and working — see [Status](#status) for exactly what each
one does. That doesn't mean there's nothing left: state save/restore and
host automation both now work (see [Saving and loading](#saving-and-loading)
and [Host automation](#host-automation)), but plenty of real, substantial
work remains around the edges — see [Roadmap](#roadmap).

## Building

No IDE required — everything happens from a terminal. First build will take
a while, since it clones JUCE via CMake's `FetchContent`; after that it's
incremental.

**Prerequisites**

| Platform | You need |
|---|---|
| macOS    | Xcode command-line tools (`xcode-select --install`), CMake 3.22+, [Ninja](https://ninja-build.org/) (optional but recommended: `brew install ninja`) |
| Linux    | A C++17 compiler (GCC 10+ or Clang 11+), CMake 3.22+, Ninja, and JUCE's usual Linux dev packages: `libasound2-dev libjack-jackd2-dev libx11-dev libxrandr-dev libxinerama-dev libxext-dev libfreetype6-dev libfontconfig1-dev libcurl4-openssl-dev` |
| Windows  | **Visual Studio Build Tools** (the "Desktop development with C++" workload) — the IDE itself is never opened, only its compiler and CMake integration are used — plus CMake 3.22+ |

**Build**

```sh
# macOS / Linux
./scripts/build.sh

# Windows
scripts\build.bat
```

Or drive CMake directly, e.g. with the bundled presets:

```sh
cmake --preset linux      # or macos / windows
cmake --build --preset linux
```

Either way, look under `build/Gallium_artefacts/Release/` afterwards for
`VST3/*.vst3`, `Standalone/*.exe` (or `.app`), and on macOS
`AU/*.component` — the exact name is `Gallium.*` or `Gallium FX.*`
depending on which variant you built (see immediately below).

The plugin is **not** auto-copied anywhere by default — the recommended
workflow is to point your DAW at `build/Gallium_artefacts/Release/VST3/`
as an extra plugin-scan folder (most hosts support this in their
plugin-path preferences), which needs doing once and then picks up every
future rebuild automatically. The alternative, copying the `.vst3` into
your DAW's standard plugin folder by hand (or building with
`-DGALLIUM_COPY_PLUGIN_AFTER_BUILD=ON` to have CMake do that copy for you)
works too, but means redoing it after every rebuild; on Windows
specifically, that standard folder
(`C:\Program Files\Common Files\VST3`) needs an elevated/admin terminal to
write to, which is exactly why auto-copy defaults off — a plain terminal
build would otherwise fail at that very last step, after everything had
already compiled successfully. Or just run the Standalone build directly
— it's a normal desktop app with JUCE's own audio/MIDI device picker, so
you can hear the plugin without a DAW at all while developing.

JUCE version is pinned via the `GALLIUM_JUCE_TAG` CMake cache variable
(currently `8.0.15`); override it with `-DGALLIUM_JUCE_TAG=...` if you want a
different release. JUCE 9 exists as of this writing — this template is
written against JUCE 8's CMake and `AudioPlayHead` API surface, so check
JUCE's `BREAKING_CHANGES.md` before bumping majors.

By default this builds **Gallium**, an Instrument-category plugin (needed
for reliable MIDI — see immediately below). Add
`-DGALLIUM_BUILD_AS_INSTRUMENT=OFF` to build **Gallium FX**, a plain
Effect, instead — either via the scripts, which forward any extra
arguments straight to CMake
(`./scripts/build.sh -DGALLIUM_BUILD_AS_INSTRUMENT=OFF`), or by adding it
to a direct `cmake -B build ...`/`cmake --preset ...` invocation, same as
any other CMake cache variable. The two are genuinely different plugin
files — see immediately below for why this exists and which one you want.

## Getting audio in

**Gallium needs both MIDI and real-time audio input to work at once, in the
same plugin instance — that's the actual requirement, and it shapes which
build variant is the default.** A hosted plugin can only ever receive
whatever its host actually routes to it; unlike the original standalone
WASAPI-based Dawdle prototype, it has no way to reach out and grab an
arbitrary DAW mixer channel directly — that's precisely the kind of
system-level tap that made the original "incompatible with a DAW" to begin
with, and part of why this is a from-scratch rebuild rather than a port.

- **Gallium** (`GALLIUM_BUILD_AS_INSTRUMENT=ON`, the default) registers as
  an Instrument. This is the slot every host guarantees MIDI delivery to —
  MIDI is the harder of the two requirements to get reliably any other way,
  which is why this is the default. Audio input isn't out of reach here
  either: several major DAWs support routing audio into a secondary/
  sidechain input bus on an instrument device, which is exactly the bus
  Gallium already declares — see the host-specific notes below for where to
  find that in your DAW.
- **Gallium FX** (`GALLIUM_BUILD_AS_INSTRUMENT=OFF`) registers as a plain
  audio Effect instead. Insert it directly on any audio track and it
  automatically receives that track's live signal with zero setup — reach
  for this if audio input matters more than MIDI for a given patch. MIDI-
  to-effect routing does exist in some hosts (notably Ableton Live 11+'s
  "MIDI From" on audio tracks, and Logic via the AU MusicEffect type this
  build uses), just less universally than MIDI-to-instrument.

Both variants declare the identical stereo input bus and share every line
of DSP/graph code — the difference is purely how the plugin identifies
itself to the host (`IS_SYNTH`/`VST3_CATEGORIES`/`AU_MAIN_TYPE`, all set
from the one `GALLIUM_BUILD_AS_INSTRUMENT` CMake option — see the comment
above it in the top-level `CMakeLists.txt`). They're named and coded
differently (`PRODUCT_NAME`/`PLUGIN_CODE`) specifically so both can be
installed side by side without one overwriting the other — nothing stops
you keeping both and picking whichever a given patch needs.

**Finding the sidechain/audio-input routing for an instrument**, by host —
caveated honestly: this project has no access to any actual DAW to verify
against, so treat the following as a starting point to search from, not a
guarantee of the current menu wording or location in your version:

| Host | Roughly where to look |
|---|---|
| Ableton Live | The instrument's device chain view — plugins with more than one input bus typically get a collapsible "Sidechain" section with an "Audio From" chooser, letting you pick any other track. |
| Bitwig Studio | The device's own header/settings — Bitwig generally exposes any extra input bus a plugin declares as a routable "sidechain" source, selectable per-device. |
| Reaper | Track routing matrix (the routing button on the track, or Track I/O) — Reaper is the least restrictive of the common hosts here and generally lets you patch almost any signal into almost any plugin input regardless of instrument/effect category. |
| Cubase | Track's input routing / the plugin's side-chain panel, where Steinberg's own sidechain-capable instruments and effects expose theirs. |
| Logic Pro | Historically the most restrictive of these for routing audio into an instrument slot — if it isn't offered directly, the Gallium FX build (via AU MusicEffect) is likely the more reliable path in Logic specifically. |

**FL Studio** genuinely doesn't fit this table as a single cell, since it
splits "where a plugin can live" into three distinct places with very
different behaviour, worth spelling out rather than compressing:

- **Channel Rack** (instruments, piano-roll-triggered) — MIDI flows here
  reliably; there's no audio-input routing exposed for a 3rd-party
  instrument sitting here as far as this project is aware.
- **A mixer insert slot** (effects) — gets that track's audio
  automatically, same as any insert effect in any host; MIDI note data
  doesn't reach a plugin in this slot.
- **Patcher**, FL's own internal plugin-routing tool — this is the one
  actually built for a plugin that needs both at once. It hosts a plugin
  and lets you wire up MIDI and audio inputs to it internally, independent
  of the Channel-Rack-vs-mixer split above. Loading the Instrument build
  inside a Patcher instance in the Channel Rack (so it still gets
  piano-roll MIDI normally) and using Patcher's own routing to also feed it
  audio from a mixer track is the most promising path for getting both at
  once in FL specifically — though this project has no way to verify the
  exact steps without FL Studio in front of it. Gallium FX as a plain
  mixer insert remains the fallback for guaranteed audio (at the cost of
  MIDI) if Patcher doesn't pan out.

**To actually verify both are working**, the default patch itself won't
show you this any more — it's deliberately just a bare, unconnected Audio
Out node now (see [Status](#status)), not a demo patch. Build a small
test patch yourself instead: add an Oscillator, toggle **Freq follows
MIDI** on it, and wire its output to both sides of Audio Out. Play a note
and you should hear it regardless of audio-input routing (MIDI
confirmed). To check audio input too, add an Audio Input node and a Math
(add) node per channel between the oscillator and Audio Out, summing the
oscillator with that same channel of Gallium's own input bus before it
reaches Audio Out — if you then hear whatever you routed into the input
mixed in alongside the oscillator, audio input is confirmed too, end to
end, in the same plugin instance. (This is exactly the shape the default
patch itself used to be, before it was simplified down to just Audio Out
— see `PluginProcessor.cpp`'s `buildDefaultPatch()` for how little there
now is to build back up.) If MIDI doesn't work at all on the Instrument
build, or audio never comes through no matter what you try in your
host's routing UI, that's worth reporting directly — with which host,
version, and what you tried — since at that point it's likely
something this document hasn't correctly anticipated for your specific
setup.

**A real bug here, now fixed, worth being upfront about:** for a while,
inserting Gallium FX as an ordinary effect silenced whatever was already
playing on the track, unconditionally, every time. The cause was internal,
not anything about host routing: `GraphEngine::process()` cleared its
entire output buffer before running the graph at all, every block, as a
defensive habit from when Gallium only ever ran as an Instrument (where
that buffer starts essentially irrelevant, since there's nothing playing
on an instrument track to begin with). For a plain insert effect, though,
that same buffer *is* the track's live audio arriving for in-place
processing — the same underlying memory `AudioInputNode` reads from — so
clearing it first meant `AudioInputNode` could only ever read silence,
regardless of what was actually routed in. Two changes fixed this:
`GalliumAudioProcessor::processBlock()` now copies the host's input into
its own dedicated buffer rather than handing `GraphEngine` a view that
aliases the same memory as the output, and `GraphEngine::process()` no
longer clears that output buffer unconditionally, since a valid graph
reaching `AudioOutputNode` (which unconditionally overwrites every
channel itself) never needed that upfront clear to begin with — it was
only ever getting in its own way.

## Status

| Node | Status |
|---|---|
| **Oscillator** | ✅ Fully implemented — sine/saw/square/triangle, frequency from a constant, a connection, or live MIDI. Frequency also has a Hz/BPM mode toggle — see [Tempo sync](#tempo-sync). `Detune`, a plain cents offset (+-2400 = +-2 octaves) applied on top of Frequency whenever it's in Hz mode, is an ordinary macro-linkable InputPort like every other parameter here — see `OscillatorNode::detuneInput`'s own header comment for why it's a node-level offset (build unison/ensemble textures by patching several independently-`Poly`'d oscillators, each with its own `Detune`) rather than a single node spawning several sub-voices per note itself, which is a larger feature — see [Roadmap](#roadmap). `Phase` sets a freshly-assigned Poly voice's starting phase (0..1, defaults to 0 — the original, only-ever behavior unless something's actually patched in) — see [Chords / polyphony](#chords--polyphony) and `phaseInput`'s own header comment for its exact, deliberately narrow scope and how a `Random` node pairs with it to decorrelate a unison stack's starting phase per note. While following MIDI note pitch (in Hz mode), `Poly` turns this one node genuinely polyphonic — hold a chord, hear a chord, entirely self-contained (its own per-note voices, up to 8, summed to its one output) rather than needing polyphony anywhere else in the graph — see [Chords / polyphony](#chords--polyphony). Output is scaled by a fixed `-13dB` (`OscillatorNode::outputGain`), the same for every waveform, so a held sine matches a widely-used reference synth's own measured level rather than this node's raw waveform math's natural full-scale (0dBFS peak) level. MIDI-follow's own mute/unmute (and, in Poly mode, every voice's own note-on/note-off) ramps through a 1ms click-guard envelope rather than switching instantly — see `OscillatorNode::gateRampSeconds`'s own comment for why an instant switch clicks essentially every time, not just occasionally. |
| **Constant** | ✅ Fully implemented — outputs a fixed value every block. Its one point of difference from an InputPort's own constant mode: an output can fan out to any number of destinations, so one Constant node can drive several inputs at once and stay in sync. Its value is backed by a real `InputPort` (purely so it can be macro-linked, see [Macros](#macros)) but that port is never shown or wireable on the canvas — this node still has no *visible* inputs, just an internal implementation detail behind its one on-node slider. |
| **Audio Out** | ✅ Fully implemented — mandatory terminal node, stereo in, writes to the host. Does *not* clamp sample amplitude to `[-1, 1]` — a genuinely hot signal is passed through as-is rather than hard-limited, which would otherwise squash it rather than just let it be loud; only a non-finite (NaN/Inf) sample is ever replaced (with silence), never a merely-large finite one. See `Nodes/AudioOutputNode.h`'s own comment. |
| **Audio Input** | ✅ Fully implemented — reads the host's input bus directly, exposed as two plain outputs, Left and Right (no channel-select or mixing choice on the node itself, the same way any ordinary audio effect just gets both channels of whatever's on its track). Which DAW channel actually *feeds* that bus, and how reliably, depends on which plugin build you're using — see [Getting audio in](#getting-audio-in). |
| **Delay** | ✅ Fully implemented — interpolated (zipper-free) delay line, up to 2 seconds, `Time` modulatable like any input, with ms/BPM/Samples modes (see [Tempo sync](#tempo-sync)). The one node type that can legitimately close a feedback loop — see [Feedback loops](#feedback-loops). |
| **Feedback** | ✅ Fully implemented — a delay line with its own feedback loop closed internally (no cycle in the graph, no block-latency caveat), `Feedback` clamped to `[-0.98, 0.98]` unconditionally so it can never sustain or grow without bound. See [Feedback loops](#feedback-loops) for the full reasoning, including why this exists alongside composing the same effect by hand from `Delay`. |
| **Math** | ✅ Fully implemented — add/subtract/multiply/divide/modulo/power, sample-by-sample. Division, modulo, and power all guard against the audio-rate cases (a zero-crossing divisor, a negative base) that would otherwise produce ±infinity or NaN — see `Nodes/MathNode.h` for the reasoning. |
| **Filter** | ✅ Fully implemented — lowpass/highpass/bandpass, selectable via a segmented toggle on the node itself. `Cutoff` and `Resonance` are ordinary InputPorts like any other modulatable input — a slider/typed constant, a connection/MIDI source, or a macro (see [Macros](#macros)) — with any of the latter three always taking precedence over the constant the same way every other node's inputs already work. State-variable ("TPT"/zero-delay-feedback) design, chosen specifically because it stays clean and stable under continuous, audio-rate cutoff/resonance modulation rather than just a fixed setting. `Slope` (6/12/18/24 dB/octave, a plain on-node knob, not an InputPort) cascades more of that same building block in series rather than a redesign per setting — see `Nodes/FilterNode.h` for the design notes and what was verified numerically before porting it to C++. A live frequency-response graph on the node itself shows the resulting curve. |
| **Range** | ✅ Fully implemented — remaps a bipolar (-1 to +1) `Input` signal into an arbitrary `[Min, Max]` range, the audio-rate equivalent of a UI slider's own "skew from midpoint" feel. `Min` and `Max` are ordinary InputPorts, same precedence rule as Filter's `Cutoff`/`Resonance`. Checking **Log** reveals a third input, `Mid` — the value `Input == 0` maps to, with the curve shaped logarithmically (exactly like a frequency knob) rather than linearly. `Mid` is always a real port on the node (never added/removed at runtime — see `Nodes/RangeNode.h` for why that would be unsafe); Log just hides/shows it and disconnects it on the way out, via a small, generically-useful addition to `Editor/NodeComponent`'s own base class (`getVisibleInputCount()`) rather than anything Range-specific. Handles Min == Max, an inverted range, Mid outside `[Min, Max]`, and out-of-range Input without ever producing NaN or Inf — see `Nodes/RangeNode.h` for what was verified numerically before porting it to C++. |
| **Sampler** | ✅ Fully implemented — loads any audio file `juce::AudioFormatManager` recognises (WAV/AIFF/FLAC/OGG/MP3 cover most cases) and plays it back through two outputs, `Left`/`Right` (a mono file feeds both equally). `Speed` is an ordinary InputPort — 1.0 is the file's own natural speed, negative plays it backwards — linearly interpolated for smooth variable-rate playback, the same unapologetically simple approach `OscillatorNode`'s own waveform generation already takes. **Manual Play/Stop and MIDI-triggered playback are independent, not the same voice** — press Play, then a MIDI note, and both sound together, summed, the same as a held chord sums multiple Poly voices; Stop silences everything at once regardless of source. **Follow MIDI** both triggers playback and transposes `Speed` around a fixed reference of middle C (`SamplerNode::midiRootNote`, not an exposed control); **Poly** (shown only while MIDI-follow is on) gives each held note its own independent voice, mirroring `OscillatorNode`'s own voice-stealing design closely. **Only while held** and **Retrigger** (also MIDI-only) govern gating and whether a new note restarts playback from the top — see `Nodes/SamplerNode.h` for the exact rules, including the one deliberate simplification worth knowing about: "new MIDI note" here means *the currently-tracked note changed*, not a literal note-on message, since `MidiState`'s own once-a-block design doesn't expose the latter. Every transition (start, stop, reaching a non-looping file's end, a Poly voice being stolen) goes through the same short click-guard ramp described in [A subtle click](#a-subtle-click), verified with the same steady-state-baseline comparison used there. **`Start`/`End` crop the file itself**, not a filter layered on top of playback — every voice's read position is relative to `Start` (0.0 always means wherever `Start` currently is, never literal frame 0), looping wraps at `End` back to `Start` rather than the file's own boundary, and this applies identically regardless of Loop/MIDI/Poly/manual Play, computed once before any voice-specific logic runs at all. Fractional (0..1 across the whole file) and, like `Speed`, ordinary macro-linkable InputPorts. The node shows a live waveform with the crop region visually dimmed outside `Start`/`End` -- see `Editor/SampleWaveformDisplay.h`. |
| **Visualizer** | ✅ Fully implemented — oscilloscope/spectrum/vectorscope, switchable via tabs on the node itself, each with its own three knobs; the only resizable node type. See [Visualizer](#visualizer). |
| **Random** | ✅ Fully implemented — no inputs, one output: a fresh, independent uniform-random sample in `[-1, 1)` every sample (true white noise), the same signal convention every other raw audio-style output in Gallium uses. Usable directly as a noise source, or rescaled through a `Range` node into some other node's own modulation input — `Oscillator`'s `Phase` being the motivating case (see `Nodes/RandomNode.h` and `phaseInput`'s own comment). Each instance seeds its own generator from a combination of its node id and its construction time specifically so that several `Random` nodes patched in parallel (e.g. one per unison layer) never produce correlated output, even though every instance is called the same number of times every single block. |

The plugin loads with a bare default patch — a single, unconnected Audio
Out node, silent until you build something — rather than a demo patch of
its own; the graph is fully live from there: right-click empty canvas to
add nodes (Audio Out is capped at one; everything else is unlimited),
drag from a port to another port to connect them (drag from an already-
connected input to pick the wire back up and rewire or disconnect it),
drag a node to move it, scroll to zoom toward the cursor, drag empty
space to pan. The Oscillator's frequency/waveform/"follow MIDI"/Poly
controls live directly on the node itself; other node types fall back to
a plain title-and-ports box until they grow their own inline controls
(see [The node canvas](#the-node-canvas) for how that extends).

The **{;} | Graph** toggle at the top switches to a plain-text (JSON)
view of the same graph — paste a patch someone shared, hand-edit one, or
have an LLM generate one from a description, then hit Save to apply it. See
[Text format](#text-format) for the full schema and worked examples.
**New/Load/Save**, on the same toolbar, work with an actual `.json` file
on disk instead — see [Saving and loading](#saving-and-loading) for how
that's a genuinely different format from the text view's own (positions
and macro assignments included, not just structure).

## Architecture

```
Source/
  PluginProcessor.*     JUCE AudioProcessor: host I/O <-> GraphEngine
  PluginEditor.*         Thin shell: embeds Editor/GraphEditorPanel
  Editor/
    GraphEditorPanel.*           Owns the toolbar (New/Load/Save-to-file, the "{;} | Graph" toggle); switches between canvas and text view; save/warning flow
    ModeToggle.*                  The "{;} | Graph" switch itself
    ConfirmationOverlay.*         Reusable in-app confirm/cancel prompt (used for both warnings and macro deletion)
    MacroLinkController.h          Tiny shared state: which macro (if any) is "armed", waiting for a slider drag -- see Macros
    MacroLinkableSlider.*           A juce::Slider that can be dragged onto an armed macro, Serum-style range bar and all -- see Macros
    MacroToolbar.*                 The macro control strip itself: one MacroWidget per macro, plus "+" -- see Macros
    NodeComponent.*               One node's box: title + delete button, ports, selection/group-dragging, port-drag-to-connect
    NodeComponentFactory.*        Picks the right NodeComponent subclass per node (see below)
    OscillatorNodeComponent.*     Inline frequency/waveform/MIDI-follow controls + Hz/BPM tempo sync + Poly checkbox; freqSlider is macro-linkable in Hz mode only
    DelayNodeComponent.*          Inline delay-time control + ms/BPM/Samples tempo sync; timeSlider is macro-linkable in ms/Samples mode only
    FeedbackNodeComponent.*       Inline Time/Feedback MacroLinkableSliders -- see Feedback loops
    MathNodeComponent.*           Inline operation selector
    ConstantNodeComponent.*       Inline value MacroLinkableSlider -- see the "odd one out" note under Macros
    FilterNodeComponent.*         Inline LP/HP/BP type selector + Cutoff/Resonance MacroLinkableSliders + Slope knob
    FilterResponseGraph.*         Live frequency-response curve on the Filter node -- simulates the exact same DSP, not a separate formula
    RangeNodeComponent.*          Inline Log checkbox + Min/Max/Mid MacroLinkableSliders -- see getVisibleInputCount() below
    VisualizerNodeComponent.*     Oscilloscope/spectrum/vectorscope tabs + per-mode knobs, resizable -- see Visualizer
    SegmentedModeToggle.*         Generic N-way "lit up text" toggle (Hz/BPM, ms/BPM/Samples, ...)
    NodeGraphCanvas.*             Hosts NodeComponents in stable "world" coords; draws cables; spawns nodes; owns selection/copy-paste/deletion
    NodeGraphEditor.*             Pan/zoom viewport around the canvas; right-click add-node menu; ctrl-drag marquee-select; Ctrl+C/V
  Graph/
    Node.h                Node/InputPort/OutputPort base types + Node::breaksCyclesAsDelay() (see Feedback loops)
    NodeGraph.*           Message-thread graph model + two-pass topological compile
    RenderSequence.h      Immutable compiled graph, handed to the audio thread
    GraphEngine.*          Publishes/consumes RenderSequences, drives process()
    MidiState.*            Per-block held-note/CC/pitch-bend state
    TransportState.h       Host tempo/transport snapshot
    TempoSync.*             Shared note-length/BPM math -- see Tempo sync
    BlockContext.h         Everything a Node::process() call needs, bundled
    NodeTypes.*             NodeType enum + factory + text-format identifiers (the "add a node type" seam)
    GraphText.*              Graph <-> JSON text conversion (parseGraphFromText / serializeGraphToText)
    GraphState.*             Graph <-> JSON *state* conversion -- positions/sizes/macro slots included, see Saving and loading
    DefaultPatch.*           The one-node "just an Audio Out" starting point -- shared by the plugin's own default and New
    CanvasGeometry.h        Shared world-space sizing (canvas + default node placement agree on this)
    Macro.h                 One macro's own state (id/name/colour/value) -- see Macros. Deliberately not a Node.
  Nodes/
    OscillatorNode.*, AudioOutputNode.*,
    AudioInputNode.*, ConstantNode.*,
    DelayNode.*, FeedbackNode.*, MathNode.*, VisualizerNode.*,
    FilterNode.*                               Fully implemented
    RangeNode.*                                Fully implemented
    SamplerNode.*                               Fully implemented
    RandomNode.*                                Fully implemented
```

### The graph model

Every node has some `InputPort`s and `OutputPort`s. An input can be in one
of four modes: a **constant** (a user-typed number), a **connection** (from
some other node's output), **midi** (driven live by note pitch, velocity,
pitch bend, mod wheel, channel pressure, or an arbitrary CC), or **macro**
(driven by one of the graph's own macro knobs, mapped through a range
specific to that attachment -- see [Macros](#macros)). Per the
original Dawdle design, an input can only have one connection; an output can
feed any number of inputs.

Every mode resolves down to a plain per-sample `float*` via
`InputPort::resolve()`, so a node's `process()` never has to branch on where
its data is coming from — `frequencyInput.resolve(ctx)` just works, whether
the frequency is a typed-in constant, a cable from an LFO, or the currently
held MIDI note.

### Concurrency: the part the old version got wrong

The graph is *edited* from the message thread (a knob move, a cable being
dragged) but *processed* on the audio thread, and those two things must
never block each other or race unsafely. Gallium's answer:

- **The mutable model** (`NodeGraph`) only ever lives on the message thread.
- Editing it (`connect`/`disconnect`/`addNode`/`removeNode`) followed by
  `GraphEngine::rebuild()` **compiles** it into an immutable,
  topologically-sorted `RenderSequence` and **publishes** it to the audio
  thread under a `juce::SpinLock` held just long enough to swap a
  `shared_ptr`. This is the same "immutable snapshot swapped under a short
  lock" approach JUCE's own `AudioProcessorGraph` uses internally.
- Removed nodes stay alive (via that `shared_ptr`) for as long as any
  in-flight `RenderSequence` on the audio thread still references them, so a
  structural edit can never free memory the audio thread is mid-block-read
  from.
- **Per-node live values** (a frequency, a waveform choice, a constant) are
  `std::atomic`s read straight off the *same* node instances the compiled
  sequence points at — no rebuild needed for a knob move, so dragging a
  slider is lock-free and instant. Rebuilds only happen for actual
  structural changes (a cable added/removed, a node added/removed), which
  are rare by comparison.
- `InputPort`'s connection fields (`sourceNode` + `sourceOutputIndex`) are
  each atomic independently rather than guarded as a pair, which means a
  torn read is possible for one block right as a rewire happens.
  `resolve()` always bounds-checks the index against whatever node the
  pointer currently holds before dereferencing, so the worst case is one
  block of silence — never an invalid read.

### Why ports are `vector<unique_ptr<Port>>`, not `vector<Port>`

`InputPort` contains atomics, which are neither copyable nor movable, so it
can't live directly in a `std::vector` — any reallocation would need to move
existing elements, which won't compile. The `unique_ptr` indirection fixes
that, and as a bonus gives every port a stable address for the lifetime of
its node, so a subclass can safely hold a `InputPort&`/`OutputPort&`
reference (see `OscillatorNode::frequencyInput`) without worrying that a
later `addOutput()` call in the same constructor invalidates it.

## The node canvas

`Editor/` splits the canvas into two components on purpose:

- **`NodeGraphCanvas`** holds a `NodeComponent` per node, positioned in
  plain, stable "world" coordinates (`Node::editorPosition`). It never knows
  pan or zoom exist.
- **`NodeGraphEditor`** wraps it, owns the actual pan/zoom state, and applies
  a `juce::AffineTransform` to the canvas via `setTransform()` — which JUCE
  cascades to the whole child hierarchy automatically, for both drawing and
  for un-transforming incoming mouse coordinates. That's what lets
  `NodeComponent`'s drag code and `NodeGraphCanvas`'s layout code stay
  completely oblivious to zoom.

The pan/zoom arithmetic itself always runs in `NodeGraphEditor`'s own local
coordinates, and `NodeGraphEditor` is deliberately never itself transformed
— only its `canvas` child is. If the same component both computed that math
*and* had the zoom transform applied to itself, mouse coordinates it
receives mid-drag would already reflect whatever transform the code is busy
changing, which self-referentially breaks the arithmetic. Keeping "the space
the math happens in" and "the space that gets visually transformed" as two
different components sidesteps that entirely.

Mouse-wheel zoom eases toward a target via a 60Hz `Timer` rather than
snapping instantly, always zooming toward whatever world point is under the
cursor (computed off the *target* transform, not the mid-animation one, so a
fast burst of scroll events composes correctly). Panning is intentionally
*not* eased — 1:1 with the mouse, since a laggy drag feels disconnected in a
way a laggy zoom doesn't.

Scrolling while the cursor is directly over a node works too:
`NodeComponent` and `NodeGraphCanvas` both manually forward `mouseWheelMove`
up to their parent, since JUCE doesn't bubble wheel events on its own the
way it does for some other event types.

**Connections.** A port dot doubles as a connection handle:
`NodeComponent::mouseDown`/`mouseDrag`/`mouseUp` hit-test against the port
rows first, and if the click started on one, notify a `Listener`
(`NodeGraphCanvas`, via a small interface) instead of dragging the node
body. `NodeGraphCanvas` tracks the in-progress drag and paints a live cable
to the cursor.

Dragging from an *output* always starts a fresh connection attempt (outputs
can fan out to many inputs, so there's no single existing wire to pick up).
Dragging from an *input* branches on whether it's already connected:

- **Already connected** — this is a rewire/disconnect gesture, matching how
  most node editors (Blueprints, TouchDesigner, Blender's node editor, ...)
  handle it: the drag picks up the wire at its *true* origin — the output
  feeding it — and detaches it from this input immediately, exactly like
  unplugging a physical patch cable. Drop it on any input (same node or a
  different one — nothing here prevents connecting a node's output back
  into one of its own other inputs; see the cycle note below) to reconnect
  the same output there. Drop it in empty space and it just stays
  disconnected, since the detach already happened at the start of the drag.
- **Empty** — nothing to pick up, so it behaves like starting from an
  output in reverse: drag to an output to create a new connection.

Because picking up a connected input calls `NodeGraph::disconnect()`
immediately rather than waiting for the drop, the audio engine genuinely
reflects "disconnected" for as long as you're holding the drag — which
matches the physical-cable metaphor rather than being a bug.

No special-casing exists to block a self-loop (an output feeding one of its
own node's inputs) or any other cycle at the UI level — `NodeGraph::compile()`
catches any cycle and, unless it's routed through a Delay node (the one
type that can legitimately close a loop — see [Feedback loops](#feedback-loops)),
marks the whole graph invalid (silencing the engine) rather than producing
a broken `RenderSequence`, so the existing safety net covers this without
the UI needing to duplicate that check.

Existing connections are drawn the same way every `paint()` call, read
straight off each `InputPort`'s live atomic state (`mode`/`sourceNode`/
`sourceOutputIndex`) — no separate "cable model" to keep in sync, the
connection *is* the source of truth already used by the audio engine.

**Every structural edit — a new connection, a disconnect, or a new node —
calls `onGraphChanged`** (a `std::function` threaded down from
`PluginEditor`, ultimately `GalliumAudioProcessor::notifyGraphChanged()`),
which republishes a fresh `RenderSequence` for the audio thread. Without
this the UI could happily rewire the graph model all day and the audio
thread would never know — this is the piece that makes edits actually
audible, and it's why `GraphEngine::rebuild()` was designed from the start
to be safe to call from the message thread at arbitrary times (see
[Concurrency](#concurrency-the-part-the-old-version-got-wrong) above).

**Spawning nodes.** Right-click on empty canvas (handled by
`NodeGraphEditor`, since it's the one component that both receives
background right-clicks and can cheaply convert the click position to world
coordinates) shows a `juce::PopupMenu` built from the `NodeType` enum via
`nodeTypeToString()`. `NodeGraphCanvas::canAddNode()` is the single source
of truth for the one placement rule that exists so far — at most one
Audio Out — and is checked both to grey out that menu item up front and
again defensively inside `addNodeAt()` itself.

**Inline controls.** `NodeComponent` is a base class now: it owns the
title/ports/dragging/port-hit-testing, and exposes a small protected
extension point (`getExtraContentHeight()` + `layoutExtraContent()`) for a
subclass to add its own child components below the ports —
`OscillatorNodeComponent` is the example. `Editor/NodeComponentFactory.cpp`
picks the right subclass per node (currently just a `dynamic_cast` check;
totally reasonable at this scale, though a `NodeType` tag stored on `Node`
itself would be the next step up if this ever needs to scale past a
handful of cases). Wiring `Editor/<X>NodeComponent` for another node type is
the natural way to move that node's parameters out of nowhere-in-particular
and onto the node itself, the same way Oscillator's already are.

**Why the canvas feels limitless.** `NodeGraphCanvas` is given a large,
fixed size (`gallium::canvasWorldExtent`, currently 50,000 world units per
axis — see `Graph/CanvasGeometry.h`) once, in `NodeGraphEditor`'s
constructor — deliberately *not* sized to match the viewport. This isn't
just a nicety: JUCE always clips a component's children to that
component's own declared bounds, independently of any transform applied to
it. Sizing `canvas` to match the viewport (which pan/zoom might naively
suggest, since "the viewport is the window into the world") would silently
cap how far a node could ever be placed or dragged, in every direction,
regardless of how far you'd panned to get there — panning only changes the
*transform* (which part of `canvas`'s fixed extent is currently on
screen), never `canvas`'s own bounds. It costs nothing at runtime: JUCE
doesn't pre-allocate a pixel buffer proportional to a component's declared
width/height (that would only happen with `setBufferedToImage(true)`, which
isn't used here) — painting is always clipped to whatever's actually
dirty/visible, exactly like `NodeGraphCanvas::drawBackgroundGrid()` already
relies on via `Graphics::getClipBounds()`.

The one thing that has to be right here — this went through a real
regression once, worth documenting so it doesn't happen again — is that
`canvas`'s own *position* within `NodeGraphEditor` must stay exactly
`(0,0)`. JUCE composes a transformed component's bounds-position together
with its transform, so any nonzero position bleeds straight into the
transform math as an unwanted translation; a component positioned at
`(0,0)` sidesteps the question of composition order entirely, since adding
zero can't go wrong either way. (Concretely: a version of this positioned
`canvas` at `(-worldExtent/2, -worldExtent/2)` to "centre the world" on the
origin, which put every node roughly 25,000px off whatever was actually on
screen — indistinguishable, from the outside, from nodes simply not
existing.) Since the position has to stay `(0,0)`, `canvas`'s own local
coordinate range can only extend in the positive direction — `[0,
canvasWorldExtent)` in both axes, not a space centred on `(0,0)`. Getting
"room in every direction" back despite that is `canvasWorldCenter`'s whole
job: `GalliumAudioProcessor::buildDefaultPatch()` places the default node
near it, and `NodeGraphEditor` starts its pan origin there too, so a fresh
patch opens with the same ~25,000 units of room in every direction rather
than being pinned into one corner of the canvas's valid range.

**Selection, moving nodes as a group, copy/paste, and deletion.**
`NodeGraphCanvas` owns which nodes are currently selected
(`selectedNodes` — raw `Node*`, never owning; see below for why that's
safe) and everything built on it:

- **A plain click** on a node not already selected replaces the whole
  selection with just that one, matching most similar apps. Clicking one
  that's *already* selected — including as part of a multi-selection —
  deliberately leaves the selection untouched, so the drag that follows
  moves the whole group rather than collapsing it down to just the node
  under the cursor.
- **Ctrl/cmd-click** a node to toggle it in or out of the selection
  without touching any other selected node.
- **Ctrl/cmd-drag on empty canvas space** is a rubber-band marquee —
  additive to whatever was already selected, the same as ctrl-clicking
  individual nodes one at a time, and recomputed fresh against a snapshot
  of that starting selection on every drag update, so a shrinking
  rectangle correctly drops a node back out rather than only ever
  accumulating more. A *plain* drag on empty space is already panning
  (see above), which is why ctrl/cmd is what distinguishes the two — the
  same reason it's also what makes toggling an individual node's
  selection unambiguous from an ordinary click.
- **Dragging any selected node moves the whole selection together**, as
  one rigid group, preserving every node's position relative to the
  others. `NodeComponent` no longer uses `juce::ComponentDragger` at all
  for this — every drag, even of a single, unselected node (which just
  becomes a selection of one the instant it's clicked), computes the
  *total* delta from wherever the gesture started and asks
  `NodeGraphCanvas` to reposition every selected node from its own
  snapshotted starting position, not by nudging incrementally frame to
  frame. That distinction matters once several nodes are moving at once:
  an incremental approach would have to keep each one's own bounds in
  sync with the others' as they're updated mid-drag, where recomputing
  every position from a fixed starting snapshot plus one shared delta
  can't drift out of step no matter how many drag events land in one
  gesture.
- **Ctrl+C / Ctrl+V** copy and paste the current selection via the system
  clipboard, encoded as the same JSON text format used for save/load and
  the text-mode editor (`Graph/GraphText.h`) — not a bespoke format.
  Copying filters a full `serializeGraphToText()` down to just the
  selected nodes and only the connections where *both* ends are in the
  selection (a connection reaching outside it wouldn't exist once pasted,
  and would otherwise make the whole paste fail to parse, the same as any
  hand-written connection referencing an undefined node). Pasting gives
  every node a fresh, graph-unique id — collisions matter here more than
  they might seem to, since pasting back into the same graph a copy was
  made from is the common case, not an edge case, and `Node::id` doubles
  as the connection wiring's own key during parsing. One honest
  limitation: `Node::editorPosition` was never part of the text format to
  begin with (see `serializeGraphToText()`'s own comment — the format
  describes the graph, not its on-screen arrangement), so a paste
  reproduces whatever fresh grid `parseGraphFromText()` already laid the
  copied nodes out into, not their exact original relative arrangement.
  A paste of something that isn't a recognisable Gallium graph snippet
  (random clipboard text, say) is silently a no-op rather than an alarming
  error dialog.
- **Every node has its own delete button**, top-right of its title bar,
  mirroring the name at top-left. It always deletes just that one node,
  regardless of what else might currently be selected — a specific button
  on a specific node deletes that node, not "whatever happens to be
  selected right now", which felt like the safer, more predictable
  reading of a *per-node* delete affordance specifically. It goes through
  the same `ConfirmationOverlay` already used for macro deletion, for the
  same reason: there's no undo anywhere in this app, so a destructive,
  permanent action gets a confirmation regardless of how it was
  triggered.

**Why raw, non-owning pointers are safe here.** `selectedNodes` (and the
transient snapshots `beginMarqueeSelect()`/`groupDragStarted()` take)
store plain `Node*`, matching how `InputPort::sourceNode`/`macroSource`
already work elsewhere in this project — never a `shared_ptr` keeping a
node alive on the selection's behalf. What makes this safe is that a
node's own deletion (`NodeGraphCanvas::deleteNodeConfirmed()`) always
scrubs it out of every one of these lists *before* the underlying `Node`
is actually destroyed, the same discipline `NodeGraph::removeNode()`
itself already applies to every other node's `sourceNode` pointers.

Not yet there: duplicating a node in place (copy/paste covers a related
need, but isn't quite the same one-click gesture), and any validation
beyond the Audio-Out-singleton rule (e.g. nothing stops you from wiring a
stereo Audio Out's Left and Right to two unrelated sources, which is
perfectly valid, or from leaving inputs unconnected, which just falls
back to their constant/MIDI value as designed).

## Macros

A macro is one knob that can drive any number of parameters across the
whole graph at once, each through its own independently-configured
range — turn "Wobble" and a filter's Cutoff and a Range node's Min can
both move together, without you having to think about which sliders
those actually are. It's also host-automatable — see [Host
automation](#host-automation) below.

**Deliberately not a node.** A macro doesn't process audio, doesn't
appear on the canvas, and never participates in `NodeGraph::compile()`'s
topological sort at all — see `Graph/Macro.h`. It's a small, separate
concept: an id, a name, a colour, and one live value, sitting in its own
row at the top of the graph (`Editor/MacroToolbar`), entirely outside the
node graph it controls.

**Attaching a parameter is a drag, not a dialog.** Click a macro's
**Link** button — it lights up, "armed" and waiting — then drag any
macro-linkable slider (Filter's Cutoff/Resonance, Range's Min/Max/Mid;
see the scope note below for which sliders these are). A small,
deliberate movement is what claims it, not a bare click, so clicking a
slider for some unrelated reason while a macro happens to be armed
doesn't silently steal it. The instant it's claimed, a coloured bar
appears right on the slider's own track, in the macro's colour, spanning
the range it'll sweep that parameter across — seeded from a sensible
spread around wherever the slider already was, the same starting point
the dialog-based version of this used to ask for explicitly. Turning the
macro's own knob afterward moves the slider's own displayed position
through that range live, in real time, so the slider always shows what
the parameter is actually doing right now, not a frozen value that
quietly stopped meaning anything the moment the macro took over.

**Adjusting the range happens on the slider too**, Serum-style: drag
either end of that coloured bar directly to widen or narrow it, at any
time, not just when first attaching. Right-click an attached slider for
**Unassign from Macro** to free it without touching anything else the
macro drives (an attached slider's own port dot also still offers this,
and its dot still recolours to match, exactly as before). Deleting the
macro (the small **x** in the toolbar) reverts every parameter it was
driving back to a plain constant and its default colour in one step —
nothing is left half-attached.

**Dragging the slider's own body — not either edge of the range bar —
repositions the whole range instead of resizing it.** Both ends of the
range shift by exactly the same amount, so its width never changes, and
wherever the macro's own knob currently happens to be pointing keeps
landing on exactly the value you drag to (worked through algebraically,
not just approximated — see `MacroLinkableSlider::moveRangeToValueAtX()`).
This is the move for "keep the shape of an already-tuned sweep, just
slide the whole thing up or down the parameter's own scale" — turning the
macro's own knob doesn't do this (that's what actually plays the range
you've set up), and neither does dragging an edge (that changes the
width itself); this is the third, independent gesture for the one thing
neither of those two already covers.

**Scope, honestly**: Filter's Cutoff/Resonance, Range's Min/Max/Mid,
Oscillator's Frequency, Delay's Time, Feedback's own Time/Feedback, and
Constant's own value are all macro-linkable.
Oscillator's and Delay's own BPM mode gets a real, deliberate
restriction rather than a half-considered special case: while either is
in BPM mode, macro-linking that slider is switched off outright (the
arm-drag gesture just does nothing there), and switching *into or out
of* BPM mode force-detaches any existing attachment. The reason isn't
cosmetic -- verified directly against `OscillatorNode::process()` and
`DelayNode::process()` before this was built, not assumed: BPM mode
repurposes the same slider to show a discrete step *index* into a
tempo-synced note-length list, not Hz or milliseconds directly, and both
node types' own DSP always interprets a resolved value as Hz/ms
regardless of what produced it. A macro range captured from a raw index
would therefore mean something completely different to the DSP than
what the slider was actually showing -- e.g. a captured range of
"index 2 to index 7" would get read back as "2 to 7 Hz" or "2 to 7
milliseconds", not any note length at all. The same reasoning is why
switching between Delay's own ms and Samples modes -- both otherwise
fine to macro-link on their own -- also force-detaches: the two are
different units (milliseconds vs. raw sample count), so a range
captured in one is equally meaningless reinterpreted in the other.

**Constant is architecturally the odd one out here**: every other
macro-linkable parameter above was already a real `InputPort` doing
double duty (Filter's Cutoff can be a plain constant, a connection, or
now a macro; only the last two of those get added here). Constant never
had an `InputPort` at all before this -- its value was a bare
`std::atomic<float>`, deliberately simpler than that, since the whole
point of the node is a literal number with nowhere for it to come from
except being set directly. Giving it a real `InputPort` (see
`Nodes/ConstantNode.h`) purely so `MacroLinkableSlider` has something to
attach to was still the right call over building a second, bespoke
macro-attachment mechanism next to `InputPort`'s own -- it reuses every
piece of existing machinery (`NodeGraph::removeMacro()`'s revert-on-
delete sweep, the port-dot-colours-by-macro painting, right-click-
unassign) for free. What keeps this from quietly turning Constant into
"a Filter input port with extra steps" is that its `InputPort` is never
shown on the canvas at all: `ConstantNodeComponent::getVisibleInputCount()`
returns `0` unconditionally, which both hides the port dot and (since
`NodeGraphCanvas`'s own drag-to-connect hit-testing already walks only
that many ports) makes it genuinely unwireable through the UI, not just
visually tidied away. Nothing stops a hand-written text-mode patch from
still setting that port to `connection` or `midi` mode directly -- the
engine itself doesn't forbid either -- but nothing in the editor ever
offers a way to reach them, which is the same "UI is where the real
constraints live, text mode is more permissive" trade-off already made
elsewhere in this project (e.g. nothing stops a stereo Audio Out's Left
and Right from being wired to two unrelated sources either).

Visualizer's nine knobs (Update/Window/dB Range and their per-mode
equivalents) are not macro-linkable, and this one's a real gap rather
than a considered restriction: they're plain `std::atomic` members on
`VisualizerNode`, not `InputPort`s at all, read directly by the editor's
own UI-thread Timer rather than resolved per-sample on the audio
thread -- the entire mechanism this feature is built on doesn't apply to
them without a more substantial change to how those nine values are
modeled first (and `specResolution` specifically is one of exactly four
fixed window sizes, not a continuous range at all -- its own version of
the same discrete-vs-continuous problem BPM mode already needed solving
properly for, not something to bolt on by analogy).

**Precedence works exactly like every other input mode.** A macro
attachment is just a fourth `InputSourceMode` (`Graph/Node.h`), alongside
constant/connection/MIDI — `InputPort::resolve()` already reads from
whichever mode is currently active, so a macro-driven port behaves
exactly like a connection or MIDI-driven one from the DSP's point of
view: dragging a wire onto an already-macro-attached port simply
replaces the attachment, the same "one input, one source" rule
connecting to any other input already follows (and, symmetrically, a
slider that's already attached to one macro won't jump to a newly-armed
different one just because you drag it — unassign it first). Ordinary
value-dragging on an attached slider is disabled outright; only the two
range handles and the right-click menu remain interactive.

**Included in the JSON**, alongside nodes and connections — see
[Text format](#text-format) for the exact `"macros"` schema. A macro's
own colour serialises as a plain `"#rrggbb"` string. This part of the
format is unaffected by the drag-to-attach UI above -- the underlying
data (which port, which range) is identical either way.

## Host automation

**Every macro is host-automatable** — turning "Macro 3" from your DAW's
own automation lane, or recording an automation pass on it, drives
whatever that macro is currently attached to, exactly the same as
turning its knob by hand. This is also currently the *only* way anything
in a Gallium patch is automatable -- a plain, unattached InputPort
constant (a Filter's `Cutoff` slider left at its default, say) has
nothing behind it a host could show in an automation lane at all, only
what a macro attached to it would.

**Why a fixed pool of generic parameters, not one host parameter per
InputPort.** A host's automation lanes need a static parameter list,
declared once when the plugin is constructed, before it ever asks what's
automatable (`GalliumAudioProcessor`'s own constructor, see
`MacroParameterPool.h`). A Gallium patch is the opposite of static --
nodes and macros come and go at runtime as you edit it, so there's no
fixed set of InputPorts to declare parameters for in the first place.
Rather than fight that mismatch, Gallium declares a fixed pool of
`Macro::maxMacroSlots` (16) plain, generically-named host parameters
("Macro 1" through "Macro 16") up front, and lets each *macro* claim one
of them -- "automate any parameter" then falls out of the mapping this
app already had before this feature existed (see [Macros](#macros)
above: a macro can already attach to any modulatable InputPort) rather
than needing a second, parallel automation-target mechanism of its own.
**This does mean 16 macros is a real, user-facing limit now**, in a way
it wasn't before -- the "+" button in the macro toolbar greys itself out
once every slot is already claimed, with a tooltip explaining why, rather
than letting you create a 17th macro that could never actually become
automatable.

**Slot assignment is stable and persists with the patch, but isn't part
of the portable text format.** Each macro remembers which of the 16
slots it owns (`Macro::hostSlot`, assigned the moment a macro is created
and kept for its whole lifetime -- never renumbered just because some
*other* macro was added or removed around it) so a saved project's
automation lanes still point at the right macro after a reload. This
lives in plugin state (`Graph/GraphState.cpp`, alongside node position --
see [Saving and loading](#saving-and-loading)), deliberately *not* in
`Graph/GraphText.h`'s own hand-editable `"macros"` schema: which host
parameter a macro automates is tied to this specific plugin instance's
own automation lanes, not something a copy-pasted patch should carry
into a different instance that may already have its own macros sitting
in those same slots. A macro that arrives with no slot data at all --
pasted text, an older save, a slot collision in a hand-edited one --
simply gets the next free slot assigned automatically
(`MacroParameterPool::reconcileSlots()`), the same as a brand new macro
does.

**Audio-thread safety took real care here, not just wiring.** The
obvious-looking implementation -- have the audio thread walk
`NodeGraph::getMacros()` once a block to see which macro owns which slot
-- is a genuine data race: that vector isn't lock-protected, and the
message thread can add or remove a macro at any time. Every raw pointer
the audio thread *already* safely follows into the graph (`InputPort::
macroSource` is the existing example) is one embedded in an object the
audio thread has some other, independent reason to be holding onto --
never one reached by walking a `NodeGraph` container directly. This
follows the same discipline for the reverse direction: `MacroParameterPool`
keeps its own fixed-size, lock-free array of `std::atomic<Macro*>`,
indexed by slot, written only by the message thread
(`reconcileSlots()`/`clearSlot()`/`clearAllSlots()`) and read only by the
audio thread (`syncFromHost()`, once a block); nothing on the audio side
ever touches `NodeGraph::getMacros()` at all. Every place a macro can be
destroyed -- `NodeGraph::removeMacro()`, `NodeGraph::clear()`, both call
sites enumerated and covered -- clears that macro's slot in this array
*before* destroying it, mirroring `NodeGraph::removeMacro()`'s own
existing "clear every `macroSource` pointing here before this macro goes
away" guarantee, just for this array instead of that field.

## Feedback loops

A cycle in the graph — anything whose output eventually feeds back into
one of its own inputs, directly or through other nodes — has no valid
processing order by default: `NodeGraph::compile()` topologically sorts
the graph once per structural edit, and a cycle means there's no node in
it that can go first without something it depends on still being
unprocessed. This isn't a limitation of the implementation; a same-instant
feedback loop is mathematically underdetermined (the classic "zero-delay
feedback" problem), the same reason every real analog or DSP feedback
patch — a delay with feedback, a self-oscillating filter — has *some*
delay somewhere in the loop, even if it's just one sample.

**`Delay` is the one node type that can supply that delay**, which is what
lets a graph cycle routed through it compile at all. This works through a
small, general extension point rather than a special case for this one
node: `Node::breaksCyclesAsDelay()` (`Graph/Node.h`) is `false` by default,
and `NodeGraph::compile()` tries a normal, strict topological sort first —
every connection counts as an ordering dependency, full stop. Only if
*that* finds an unresolvable cycle does it retry once more, this time not
counting a connection as an ordering dependency when it feeds a node whose
`breaksCyclesAsDelay()` returns `true`. `DelayNode` is the only node that
currently overrides it.

This two-pass design is deliberate, not incidental: it's what keeps a
Delay used in an ordinary, non-looping chain (`Oscillator → Delay → Audio
Out`, no feedback at all) **fully sample-accurate**, with zero difference
from any other node — nothing is ever relaxed unless a cycle actually
forces it. An earlier, simpler version of this idea (unconditionally
letting Delay skip its own ordering dependency) was rejected specifically
because it would have made even that plain, non-cyclic case nondeterministic:
whether Delay happened to run before or after its input source would come
down to id-based tie-breaking in the sort, not anything about the patch
itself.

**The honest caveat**, for when a Delay *does* close a loop: because
Gallium processes a whole block at a time and a cycle-breaking Delay is
free to run before its own input source has produced this block's data,
the value it captures for its own history can end up being last block's
value from that source rather than this block's — so the effective
feedback delay is your configured `Time` **plus up to one host block
period** (commonly well under a millisecond up to a few tens of
milliseconds, depending on the host's buffer size). For delay times that
are long relative to that — echoes, slap delays, anything from tens of ms
up — this is negligible. For delay times shorter than or comparable to the
block size, it becomes a more noticeable, somewhat block-size-dependent
offset. True sample-accurate feedback within a single block would need
nodes in a cycle to be interleaved sample-by-sample rather than each
processing its whole block in one call, which is a real architectural
change Gallium doesn't make today.

`DelayNode` itself (`Nodes/DelayNode.cpp`) has no built-in feedback amount
— that's a deliberate design choice, not a missing feature. Wire its
output back into an upstream input (through a Math multiply node for a
controllable feedback gain) to build an actual echo/feedback effect, the
same composable way any other patch gets built here, rather than baking a
second, redundant way to do the same thing into the node itself — see
[Text format](#text-format) for a complete, working feedback-echo patch
built exactly this way. Its ring buffer is sized once for a fixed 2-second
maximum (`DelayNode::maxDelayMs`) and, importantly, is **not** cleared on
every graph rebuild the way node buffers generally are — `GraphEngine::rebuild()`
re-prepares every node on every structural edit, so if the delay line's
history were wiped along with everything else, adding an unrelated node
anywhere on the canvas would silently reset any feedback loop's
accumulated signal. `DelayNode::prepare()` only reallocates (and only then
clears) when the required ring size actually changes — the first
`prepare()` call, or a genuine sample-rate change — specifically to avoid
that.

**`Feedback` (`Nodes/FeedbackNode.cpp`) exists because the pattern above is
easier to get wrong than it looks.** Composing a feedback loop by hand
means remembering to insert that Math multiply gain stage yourself, and
forgetting it — or wiring the delay's raw output straight back in, or
just typing `1.0` instead of `0.4` into the multiply — produces a
unity-or-greater-gain loop with nothing to make it decay. Because a
cycle-breaking Delay picks up its history from *last* block's data (see
the honest caveat above), that's not a slowly building problem either: it
accumulates a full step *every host block*, which reaches an unusable,
clipped mess within a fraction of a second of any sustained input, not
gradually over time. `Feedback` closes an identical delay-with-feedback
loop entirely *inside* its own `process()` — sample-accurate, no cycle in
the graph at all, no block-latency caveat — and clamps its own Feedback
input to `[-0.98, 0.98]` unconditionally, regardless of what drives it (a
constant, a connection, MIDI, or a macro). That's what actually
guarantees the loop can never sustain or grow without bound, mathematically,
not just "as long as you remember the gain stage": with `|feedback|`
always held strictly below 1, it's guaranteed to decay toward a finite
steady state. With Feedback at `0`, its output is identical, sample for
sample, to a plain `Delay`'s (verified directly, not assumed). Reach for
`Delay` composed by hand instead when the loop needs to do more than a
single delay-and-gain — cross-channel feedback, feedback routed through a
filter, anything `Feedback` alone can't express.

## Tempo sync

`OscillatorNode`'s `Frequency` and `DelayNode`'s `Time` each have a mode
toggle on the node itself (`Editor/SegmentedModeToggle`, a generic N-way
"lit up text" switch — Oscillator's is Hz/BPM, Delay's is ms/BPM/Samples).
Both nodes' BPM mode is built on the exact same shared math
(`Graph/TempoSync.h`), so they behave identically wherever the concept
overlaps.

**In BPM mode, the slider itself becomes a discrete step control**, not a
continuous Hz/ms slider — this is a deliberate UI choice, not just an
internal snapping detail. Its range becomes an integer index into the
current sorted list of enabled note lengths, and its text box shows the
step's name ("1/4", "1/8 t", "1/4.") via `Slider::textFromValueFunction`
instead of a raw number. Dragging it steps directly between named tempo
divisions, the same way a synced-rate knob works on many hardware/plugin
delays and LFOs.

**Which steps are available** is controlled by three independent toggles,
each contributing its own full family rather than modifying the others —
any combination, though the buttons themselves refuse to let all three be
off at once (a click that would leave zero enabled is reverted), since an
empty step list would leave the slider with nothing to show:

- **4/4** (straight) — the standard binary note-length sequence, 1/128
  note through 4 whole notes (10 lengths: 1/128, 1/64, 1/32, 1/16, 1/8,
  1/4, 1/2, 1, 2, and 4 whole notes). On by default.
- **Trip** (triplet) — the same 10 lengths, each labeled with a trailing
  " t" (e.g. "1/4 t"), 2/3 the duration of its straight counterpart (3 fit
  in the space of 2 — shorter, so higher frequency for Oscillator).
- **Dot** (dotted) — the same 10 lengths again, each labeled with a
  trailing "." (e.g. "1/4."), 1.5x the duration of its straight
  counterpart (a dot adds half the value again — longer, so lower
  frequency for Oscillator).

With all three on, that's up to 30 distinct steps, sorted by actual length
rather than grouped by family (a fast triplet can land between two
straight lengths). `Graph/TempoSync.h`'s `Step` stores each one as a
tempo-independent `lengthInQuarterNotes` plus its label; converting that
to an actual frequency or duration only happens once a tempo is known
(`frequencyHzFromLengthInQuarterNotes()` / `durationSecondsFromLength...`
and their inverses), which is also why the step *list itself* doesn't need
rebuilding when tempo changes — only when the sync toggles do.

**If the input is modulated — a connection or MIDI, not just this node's
own constant — the slider still moves, snapped to whichever step it's
currently nearest**, live. This needed two small additions beyond the
node's own DSP: `OscillatorNode`/`DelayNode` each publish their last-known
host tempo and last-*effective* (already-snapped) value as plain atomics,
written once per block from `process()` on the audio thread; the node's
own editor component polls those on a 20Hz `Timer` and repositions the
slider to match (`dontSendNotification`, so this never writes back into
the model — it's a read-only display update), skipping the update while
the slider is actively being dragged so it doesn't fight the user's own
gesture. The same nearest-step search, done purely in
`lengthInQuarterNotes` space, is what the slider uses right after a mode
switch or a sync-toggle change too, so its position always reflects
whatever the DSP is actually doing rather than resetting to step 0 for no
reason.

**BPM comes from the host's transport** (`TransportState::bpm`, threaded
through every node via `BlockContext::transport`); off the record of a
real playhead (rare, but not impossible — a headless render, say) it
falls back to 120.

**Whether a chosen step's rate should track live tempo changes is a
separate, explicit choice** — a "Live tempo" checkbox, shown alongside the
sync family toggles, **off by default**. This exists because continuously
*re-searching* the candidate set from live tempo every block — take the
raw input value, find whichever candidate is closest to it right now —
means the winning candidate can occasionally flip to a neighboring note
length if tempo drifts across the boundary between two candidates, not
just smoothly rescale. That's a genuinely useful, intentional feature for
a patch that should always resolve to whatever's truly closest to a fixed
raw value — hence the checkbox, not its removal — but it's a surprising
*default*, and it's not actually what "the rate should speed up with
tempo" means: that just means recomputing one fixed note length's rate
from the current tempo, with nothing to search or flip between.

So checkbox off does something more specific than "ignore tempo
changes" — it separates *which note length is chosen* from *what that
length's rate currently is*. `OscillatorNode`/`DelayNode` each hold an
`anchoredLengthInQuarterNotes` (e.g. "exactly one quarter note",
independent of any particular tempo) plus a `hasAnchoredLength` flag. The
editor calls `setAnchoredLength()` whenever the user picks a new step or
(re-)enters BPM mode — that's the only thing that changes *which* length
is anchored. Every block, regardless of whether anything changed,
`process()` recomputes that length's *current* frequency or delay time
directly from the host's live tempo — `freq = liveBpm / (60 * length)` for
Oscillator, the equivalent in milliseconds for Delay — a plain
proportional relationship with no search step at all. That direct
recomputation is what makes a chosen step's rate continuously and
automatically track live tempo changes with the checkbox off, smoothly
and without ever being at risk of resolving to a different note length
than the one actually chosen. Checkbox on skips the anchor entirely and
falls back to the continuous re-search described above, using live tempo
every block, exactly as if BPM mode had no separate concept of "which
length is chosen" at all — closer to a classic hardware sync knob.

Both paths are bypassed the same way when the input is a connection or
MIDI rather than this node's own on-node constant — a continuously
modulated raw value has no single "chosen length" to anchor to in the
first place, so it always uses the search-based path regardless of the
checkbox, snapped fresh against live tempo every block (this is also
where the live-tracking slider behavior mentioned above comes from).

One more piece worth naming: `hasAnchoredLength` defaults to false on a
freshly constructed node, and `setFrequencyMode()`/`setTimeMode()` reset
it to false too, so BPM mode always starts from a length freshly derived
from whatever's in the input rather than a stale one from the last time it
was active. If `process()` ever finds itself needing an anchor that
genuinely doesn't exist yet — most notably, a saved patch being loaded and
played before its editor has ever been opened, where nothing else would
have called `setAnchoredLength()` — it derives one itself, once: snap the
raw constant to the nearest live-tempo candidate, the same search the
"Live tempo on" path uses, then hold that as the anchor from then on. This
is a real, intended case, not a fallback for a bug — audio can run in a
DAW before a plugin's editor window has ever been opened at all.

**Switching modes doesn't try to preserve the exact effective value.**
Landing on the nearest step when you switch into BPM mode (above) is a
reasonable starting point, not a guarantee that the pitch or delay time
stays the same — a step's musical length is fixed, but what frequency or
duration that corresponds to depends entirely on tempo, which has no
relationship to whatever raw Hz/ms number was in the input before you
switched. Going back to Hz/ms/Samples similarly just resumes reading
whatever's currently in the input as a plain continuous number. Adjust the
value again after switching if you're chasing something specific; this is
a deliberate simplicity choice, not an oversight, and both nodes behave
identically in this respect.

**Real-time safety.** Every candidate array the audio thread touches
(`TempoSync::maxCandidates`, currently 30) is a fixed-size stack array,
never a heap-allocating container — this is computed fresh every block on
the audio thread, so it has to be. `TempoSync::collectLengthsInQuarterNotes()`
(tempo-independent note lengths only), `collectDurationsInSeconds()` (now
implemented in terms of the former), and `snapToNearest()` are all
`noexcept` and allocation-free for exactly this reason.
`collectLabeledSteps()` and the nearest-step search used for the UI's step
list and live tracking are a deliberately separate, UI-thread-only half
of this file — they build `juce::String` labels and a `std::vector`, which
is fine on the message thread and never called from `process()`.

## A subtle click

**Starting or stopping `Oscillator`'s MIDI-follow (mute/unmute when a note
is pressed or released) used to switch instantly, and that's audible as a
genuine click, not a rare edge case.** `renderSample()` at whatever phase
the oscillator happens to be at is essentially never sitting at exactly
0 the moment a note starts or stops -- for a 440Hz sine, for example,
that's true for all but two instants out of every cycle -- so an instant
jump from silence to `renderSample()`'s own output (or back) reaches
straight into a discontinuity on almost every note, not occasionally.
This is the same reasoning that makes a 0-sample delay's own write-then-
read trick, or a filter's coefficient smoothing, worth the trouble
elsewhere in this codebase: a mathematically correct instant transition
is still an audibly wrong one whenever what's being switched isn't
already at zero.

**The fix is a short linear ramp, `OscillatorNode::gateRampSeconds` (1ms,
under 45 samples at any real sample rate) long, applied on both sides of
the transition** -- fading in on note-on, fading out on note-off --
rather than the old hard on/off. A ramp this short is nowhere near long
enough to read as an actual fade-in/fade-out (nothing about the note's
own attack or release character changes), just long enough that the
transition itself stops being a discontinuity: verified directly, not
just reasoned about -- the transition's own worst-case sample-to-sample
change measures *no larger* than what a held note's own waveform already
produces moment to moment during perfectly ordinary, steady playback
(the earlier, naive version of this same check initially "failed" a
much stricter bar before that comparison was corrected -- worth being
upfront about, since it's exactly the kind of naive threshold that looks
rigorous but actually just re-discovers that oscillators vary sample to
sample, which was never in question), and roughly 17x smaller than the
old instant jump's own worst case.

**In Poly mode, this is per voice, not a single shared ramp** -- see
[Chords / polyphony](#chords--polyphony) below for what that actually
requires (a voice can't be freed for reassignment the instant its note
releases any more, or its own fade gets cut off exactly where the
original bug was). Any other node with a similar hard on/off -- there
isn't one today -- would want the same treatment for the same reason.

## Chords / polyphony

**`Oscillator`'s `Poly` checkbox** (shown only while `Freq follows MIDI` is
on) turns that one node genuinely polyphonic — hold a chord, hear a
chord — entirely by itself, with nothing else in the graph needing to
know or care. It only ever does anything in one specific combination:
Frequency in Hz mode, following MIDI note pitch. In BPM mode, or with any
other Frequency source, `Poly` is silently inert rather than an error —
"which frequencies are reachable" and "more than one frequency at once"
are answering different questions, and BPM mode's own note-length concept
doesn't have a coherent "chord" of its own the way a set of held MIDI
pitches does.

**This is deliberately *not* the same thing as polyphonically processing
the whole graph.** `MidiState` (`Graph/MidiState.h`) already tracked every
currently-held note internally, as a stack, purely to support its own
monophonic last-note-priority fallback (release the top note, hear
whichever one under it is still held) — `getHeldNotes()` is a small,
additional, read-only view onto that same stack, and `Oscillator` is
currently the only thing that reads it. A generically MIDI-driven
`InputPort` anywhere else (an oscillator not in Poly mode, a filter
`Cutoff` following MIDI, anything) still only ever sees the single,
monophonic "current" note, completely unaffected by Poly mode running
elsewhere in the same patch. Making the *entire* graph polyphonic — every
node duplicated once per active voice — is a real, bigger architectural
question that remains open (see the Roadmap); this feature answers a much
narrower one well: "I want to hear a chord out of my oscillator."

**Voice allocation is sticky and self-contained inside `OscillatorNode`**
(`Nodes/OscillatorNode.cpp`, `updatePolyVoices()`/`processPoly()`), up to
`OscillatorNode::maxPolyVoices` (8) at once:

- Each held note gets its own voice — its own phase, running at its own
  pitch — for as long as it's held, however other notes around it come
  and go. Releasing one note of a chord only ever silences *that* note's
  own voice (through its own brief fade-out, see below); it never bends
  or reassigns any of the others, since each voice stays bound to the
  specific note it was given until that note's own release, not to a
  *position* (e.g. "second-lowest held note") that could shift out from
  under it.
- A freshly assigned voice starts at whatever `phaseInput` currently
  resolves to (0..1, wrapped defensively into that range regardless of
  what's connected) rather than always at a fixed 0 — see
  `OscillatorNode::phaseInput`'s own header comment for the exact scope:
  it matters *only* at this one moment, has no effect on an
  already-running voice, and does nothing at all outside Poly (mono has
  no equivalent "a voice just started" moment to hook into). Left
  unpatched, `phaseInput` resolves to its own base default of 0.0, so
  this is the *exact* original always-0 behavior unless something's
  actually been patched into it — deliberately left as an ordinary,
  unopinionated `InputPort` rather than this node deciding unilaterally
  that starting phase should ever be anything other than 0 by default.
  An earlier version of this feature did make that call — a private,
  per-node `juce::Random` that unconditionally randomized every voice —
  which solved a real problem (several `Oscillator` nodes patched in
  parallel at slightly different `Detune` amounts, all fed the identical
  MIDI stream, used to all start every note perfectly phase-aligned and
  only gradually drift apart as their slightly different frequencies
  ran, producing the same deterministic phasing/comb sweep on every
  single note — real analog unison never has this problem, since
  free-running analog oscillators were never phase-locked to begin with)
  but wasn't this node's decision to make on everyone's behalf. The same
  result is available as an explicit, opt-in patch instead: a `Random`
  node's own raw output (see `Nodes/RandomNode.h`), rescaled through a
  `Range` node into `phaseInput`'s expected 0..1, once per unison layer,
  each with its own `Random` instance. Re-pressing a note while its
  *previous* voice hasn't finished its own release fade yet (rare in
  practice, but possible) is the one exception: that still-fading voice
  simply reverses direction and ramps back toward fully open again, from
  wherever it currently sits, rather than being forced into a fresh
  retrigger that would itself introduce a new discontinuity -- see
  [A subtle click](#a-subtle-click) for why that reversal, not a reset,
  is what actually stays click-free here.
- A released voice doesn't free up the instant its note lets go -- it
  keeps sounding, fading, until its own release ramp actually reaches
  silence, and only *then* becomes available for a new note or for
  stealing. Skipping this and freeing it immediately was the bug: the
  next block to touch that "freed" voice would either leave its fade
  audibly unfinished or, if immediately reassigned, cut it off outright,
  both being exactly the discontinuity this mechanism exists to remove.
- Holding more than 8 notes at once steals whichever voice was assigned
  longest ago — verified directly (a dedicated allocation/stealing test,
  not just reasoned about) against a full scripted sequence: a chord held
  and partly released, a released note re-pressed into a *different* free
  voice after its old one has genuinely finished releasing, and a 9-note
  press correctly stealing exactly the oldest of 8 already-sounding
  voices, in the right order, every time.
- Every active voice's waveform sums together into the same single audio
  output, **unscaled by how many notes happen to be held** — a chord is
  supposed to come out louder than one note, the same as a real
  instrument. `AudioOutputNode` no longer hard-limits its own output at
  all (see [Status](#status)), so a full chord genuinely does come out
  louder rather than being squashed back down to whatever one note alone
  would measure.

**Text format**: `"poly": true`/`false` (default `false`) on an
`"Oscillator"` node's own `"properties"` — a plain on/off setting, not an
`InputPort`, for the same reason `Filter`'s `Slope` isn't one either (see
[Status](#status)): there's no meaningful value "between" off and on.

## Visualizer

One node, three displays, switchable via tabs on the node itself
(`Editor/SegmentedModeToggle`, the same reusable "lit up text" switch the
tempo-sync nodes use) — only one is shown at a time, chosen by
`VisualizerNode::displayMode`. It's also the one node type in Gallium
that's user-resizable: drag the small grip in its bottom-right corner.

**Two inputs, Left and Right, not a single mono `In`** — specifically
because the vectorscope needs both to mean anything at all. The other two
modes just use whichever channel(s) are relevant to them, so feeding only
Left works fine for those; the vectorscope would just show a flat
horizontal line in that case, which is the mathematically correct result
for "Right is always silence," not a bug.

**All the analysis and rendering work happens in the editor component, on
the message thread, on a `Timer` — never in `process()`.** The audio
thread's entire job is unchanged from the original placeholder: write
both channels into a ring buffer, nothing else. An FFT-equivalent
computation and drawing have no place in a real-time callback, and
there's no reason they'd need to be there: nothing downstream depends on
a visualizer's output (it has none), so there's no correctness reason for
this work to happen any faster than a display needs to redraw.

**Each mode has its own three knobs**, shown only while that mode's tab is
active, and persisted on `VisualizerNode` itself (not just the editor) so
they round-trip through the text format like any other node property. A
single `Timer` runs at a fixed, fast 120Hz internally — matching the
highest "Update" setting any mode allows, since the throttling below can
never actually refresh faster than this native tick rate — but each
mode's own "Update" knob (1-120Hz, defaulting to 60) throttles how often
that mode's data actually refreshes (a `repaint()`, and for Spectrum also
a fresh analysis pass) by tracking elapsed time against the chosen
interval — switching tabs resets that tracking immediately, so a
newly-selected mode doesn't sit waiting out whatever was left of the
previous mode's interval.

- **Oscilloscope** — amplitude over time, both axes labelled and
  genuinely calibrated rather than just shaped like a waveform. **Window**
  sets how much history is shown, in milliseconds (converted to a sample
  count using the current sample rate each time it's read, clamped
  against the capture buffer's actual size) — the time axis divides that
  exact value into four labelled steps, so it always matches what's
  actually plotted (sample *i*'s true elapsed time is *i*/sampleRate,
  putting the right edge within one sample period of exactly Window's
  value). **Update** sets the redraw rate. **dB Range** is a visual gain
  in dB applied to the waveform before drawing, not a measurement — 0dB
  is unity (a full-scale ±1.0 signal fills the usual ~45% of the panel
  height), positive values zoom in on quiet signals, negative values
  leave more headroom before a loud signal reaches the edges. The Y-axis
  is labelled in dBFS, 6dB per gridline, and *recomputes those labels
  from the current gain* every time it's drawn rather than showing a
  fixed scale: the edge of the plotted range always reads
  `-`(dB Range knob's value), since that's the true raw signal level
  gets zoomed up (or down) to reach that edge — turning the knob up
  doesn't just visually zoom the trace, the axis relabels itself to say
  what level you're actually now looking at. Verified numerically (a
  range of gain settings, each checked against where a signal at a given
  raw dBFS level would actually plot) before being ported to C++. Drawn
  as two overlaid line paths, warm-colored for Left and cool for Right.
- **Vectorscope** — a Left/Right Lissajous plot, rotated 45 degrees into
  mid/side coordinates (`mid = (L+R)/√2`, `side = (R−L)/√2`) rather than
  plotted as plain X/Y, so mono content (Left equals Right) reads as a
  vertical line — the conventional "goniometer" orientation most
  professional stereo scopes use, rather than a diagonal one. Both axes
  carry labelled tick marks (at ±0.5 and ±1.0 of the un-zoomed radius) for
  exactly this reason: a ring drawn around the centre would represent a
  *combined* magnitude (√(mid²+side²)), not what a specific X or Y
  position actually means, so straight Cartesian gridlines were used
  instead — Side ticks along the bottom, Mid ticks along the left.
  **Update** sets the redraw rate; **Range** is a plain linear scale
  factor (not dB, unlike the other two modes' own gain controls — a
  goniometer's amplitude axis is conventionally read as a plain ratio,
  not a level) applied to the plotted points, 1.0x being the original
  spread — the tick labels divide by the same factor
  (`tickValue = fraction / Range`), so, like the Oscilloscope's axis,
  they always show the true mid/side value a given position represents
  rather than a fixed scale that would silently go stale the moment Range
  changes; also verified numerically before being ported to C++.
  **Samples** is how many of the latest samples get plotted per redraw —
  more gives a denser, more persistent-looking trace at some CPU cost,
  fewer gives a sparser one.
- **Spectrum** — a live analyzer curve, magnitude (dB) against frequency
  (log scale, low on the left through high on the right, matching how
  Ozone's or FabFilter's own EQ spectrum displays read) — **not** a
  scrolling time/frequency waterfall. There's no accumulated history at
  all: 100 fixed, log-spaced frequency points spanning 20Hz to Nyquist,
  each holding one continuously-updated dB value. Both axes are labelled:
  frequency gridlines at 100Hz/1kHz/10kHz (log-spaced to match the curve
  itself, so a gridline always lands exactly where that frequency
  actually falls), and dB gridlines in four even divisions from 0 at the
  top to -(dB Range) at the bottom — recomputed from the current dB
  Range knob every time it's drawn, the same "the axis updates with the
  knob" principle as the Oscilloscope's.

  **Resolution** is the DFT window size in samples — one of 512, 1024,
  2048, or 4096 (a discrete choice, not a freely continuous range, since
  those are the sizes that actually make sense for this — matching how
  Ozone's own analyzer names this same control), larger trading time
  resolution/smoothing for finer frequency resolution. **Update** sets how
  often the analysis re-runs (capped lower than the other two modes' own
  Update knobs — see the direct-DFT cost below). **dB Range** sets the
  vertical axis span, 0dB always at the top and this many dB below that at
  the bottom.

  Each update, a *fast-attack, slow-release* decay is applied to every
  point — jump up to a louder reading immediately, but fall at most 3dB
  per update when the signal gets quieter — which is what gives a real
  analyzer curve its recognisable smooth "breathing" look rather than a
  jittery one. The raw per-point dB values are what's smoothed and stored,
  not a pre-normalised 0..1 range, specifically so turning the dB Range
  knob doesn't retroactively distort values that are already mid-decay.

  This mode deliberately does **not** use `juce::dsp::FFT`, even though
  that module is linked and available. Instead, for each of the 100
  log-spaced target frequencies, it directly computes the windowed DFT
  magnitude at exactly that one frequency: a plain `O(windowSize)` sum of
  `sin`/`cos` terms per point, the textbook definition of the Fourier
  transform evaluated at an arbitrary frequency rather than the standard
  evenly-spaced bins an FFT produces. This was a deliberate tradeoff, not
  an oversight: it sidesteps ever needing to remap linear FFT bins onto
  log-spaced display points (the target frequencies already *are* the
  points), and it doesn't depend on getting `juce::dsp::FFT`'s exact
  buffer-layout contract right — a real concern for a change like this
  made without a compiler in the loop to check against. The formula
  itself is about as basic as real-DSP code gets, and was verified
  numerically (known test tones at known frequencies, checked against the
  expected peak; the frequency-to-pixel mapping was separately checked to
  be an exact inverse of the pixel-to-frequency one used to place the
  points, so grid lines and curve can't drift apart) before being ported
  to C++. At 100 points this is negligible at a modest update rate, but
  Resolution and Update both push the same `O(windowSize)`-per-point cost
  linearly, and Update now goes up to 120Hz (see below) specifically
  because that's genuinely useful for Oscilloscope/Vectorscope, which have
  no such cost at all — Spectrum inherits the same range since a single
  "Update" knob concept across all three modes is simpler than a
  mode-specific ceiling, but 4096 Resolution combined with a 120Hz Update
  is a real, non-trivial chunk of a CPU core, not merely "negligible" the
  way a lower setting is. Turning either one down is the fix if that
  combination ever feels sluggish; neither is clamped lower to preempt it.

**Resizing** is otherwise unique to this node type. `Node` gained
`editorWidth`/`editorHeight` (0 meaning "not customized, use the type's
default") alongside its existing `editorPosition`, and — like
`editorPosition` — neither is round-tripped through the text format: the
text format doesn't preserve exact layout/visual details for any node
type, and there's no reason a resized height should be the one exception.
`NodeComponent::setEditorSize()` is the generic mechanism (clamped to a
sensible minimum so the title bar and ports always stay usable); dragging
the grip is what actually calls it here, but nothing about the mechanism
is Visualizer-specific, so a future resizable node type would reuse it
directly rather than needing its own version.

`NodeComponent::updateSize()` (the thing both `setEditorSize()` and every
node's own constructor call) unconditionally calls `resized()` now,
rather than relying solely on `setSize()`'s own automatic "only if the
size actually changed" behaviour. That mattered here specifically:
`updateSize()` runs once from the base `NodeComponent` constructor,
before a subclass's own child components (this node's knobs, for
instance) exist yet, and again from the subclass's own constructor after
adding them — and for a node that already has a stored custom size (i.e.
one that's been resized before, then had its editor component rebuilt,
e.g. because some unrelated canvas edit triggered
`NodeGraphCanvas::refreshFromGraph()`, which tears down and rebuilds
every `NodeComponent` from the graph's existing nodes regardless of
which one actually changed), both calls compute the *identical* size, so
the second call's `setSize()` was a no-op as far as JUCE's own change
detection was concerned and never re-triggered a layout pass against the
now-complete set of children. They'd sit at their default zero-size
bounds — invisible — until something else forced a genuinely different
size, such as a manual resize. This is a base-class fix, not something
special-cased for Visualizer, so it protects any future resizable node
type from the same failure mode too.

A second, related gap turned up alongside the first: `layoutExtraContent()`
only ever assigns bounds to whichever mode's knobs are active *at the
moment it runs* — the other two groups are left untouched, still sitting
at whatever bounds they last had (their construction-time default of
zero, the first time around). Switching tabs only toggles which group is
*visible* (`showKnobsForCurrentMode()`); it doesn't, by itself, change
the node's overall size, which is the only thing that normally triggers
a fresh layout pass. So a mode's knobs would only ever get real bounds
the first time a layout pass happened to run while that mode already
was the active one — in practice, only via a resize — meaning every tab
*other than* whichever one happened to be active during the last resize
showed no knobs at all the first time it was selected. The mode toggle's
own `onChange` handler now explicitly calls `resized()` after switching,
so selecting a tab always positions its knobs immediately, without
depending on a resize ever having happened while that particular tab
was current.

## Subgraphs

A **subgraph** is a graph used as a node. Build something once — a filter
section, a vocoder band, an effects chain — and drop it into any graph as a
single **Subgraph** node, as many times as you like, nested as deep as you
like.

### Making one

Right-click the canvas → **Subgraphs**:

- **New Graph…** — name it, and a Subgraph node appears using a brand-new
  graph that starts as a Graph Input wired to a Graph Output (so it passes
  audio straight through until you build something). Click **Open** on the
  node to go inside.
- **Existing Graph ▸** — every graph you've saved in this project.
- **From File…** — any exported graph or project file; its top-level graph
  (and every graph it uses) is added to this project's saved graphs.

### Sockets: Graph Input, Graph Output, and macros

What a Subgraph node exposes is decided *inside* the graph:

| Inside the graph | On the Subgraph node |
|---|---|
| **Graph Input** node | an input socket, named after the node's **Name** |
| **Graph Output** node | an output socket |
| **macro** (the toolbar inside the graph) | a **knob**, stacked vertically under the sockets, in the macro's own colour — with its own input dot, so it can be wired too |

- Sockets are ordered by each boundary node's **Order** number (not by where
  it sits on the canvas), so moving nodes around never reshuffles them.
- Renaming a Graph Input/Output or a macro renames the socket in place.
  Adding, removing or reordering one rebuilds the node's sockets; every cable
  plugged into a socket that still exists stays plugged in.
- A **macro knob** on the Subgraph node sets that macro inside, exactly like
  turning it from inside the graph. Wire a signal into its dot and the macro
  follows the signal *per sample* (clamped to 0–1), so an LFO into a subgraph
  macro is smooth. Arm one of the parent graph's macros (**Link**) and drag a
  subgraph knob to put the knob under that macro; right-click to unassign.
  Knob values belong to each node — two nodes using the same graph can be set
  differently.
- An unconnected **Graph Input** outputs its **Default** value. That's also
  what it does in the top-level graph, where nothing feeds it — so a graph can
  be built and auditioned at the top level and reused as a subgraph later
  without rewiring.
- Only the **top-level** graph's Audio Out reaches the DAW; you can't add one
  inside a subgraph (use Graph Outputs). Macros inside a subgraph never take
  one of the 16 host-automation slots — automate them through a top-level
  macro instead.

### Linked, modified, saved

- A graph you've **saved** (Save ▸ **Save Graph…**) never changes. Every node
  placed from it is **linked** to it: same graph, independent audio (each
  node runs its own copy — own oscillator phases, delay lines, sampler
  playheads).
- **Editing inside a linked node** — anything: a node, a cable, a value, a
  position — turns *that one node* into a **modified** copy. Every other node
  stays linked to the saved original. (Turning a Subgraph node's macro knobs
  from the outside isn't editing the graph, so it doesn't count.)
- To keep a modified copy, **Save Changes as a New Graph…** under a new name
  (a saved graph's name stays with its unchanged content). The node is then
  linked to the new graph. **Revert to Saved Graph** throws the changes away.
- A **New Graph** starts **unsaved** until you save it under any name.
- A saved graph can only contain saved graphs — save (or revert) anything
  modified inside it first; the Save dialog tells you which.

### Getting around

- **Graphs panel** (left, toggle with **Graphs**): a tree of which graphs
  are inside which — one row per Subgraph node, nested as they're nested,
  with *modified* / *unsaved* tags; two nodes using the same graph side by
  side are numbered #1, #2. Click a row to open it. **Saved Graphs** below
  lists the library with how many nodes use each. Right-click either for
  rename / save / revert / export / delete.
- **Breadcrumb** (top bar): `Main › Filter Bank › Band` — click any part to
  go back up.
- **Open** on a Subgraph node steps into it. Each graph remembers its own
  pan/zoom while the editor is open.

### Saving

**Save ▸ Save Project…** writes the project **both ways**, side by side:

```
My Patch.json            <- bundle: one self-contained, valid file
My Patch/
  project.json           <- the top-level graph + a reference to each graph file
  graphs/
    filter-bank.json     <- one file per graph, each valid on its own
    band.json
```

Load accepts either one (open `My Patch/project.json` for the folder form),
**any single graph file** from a `graphs/` folder (it finds the graphs it uses
next to it), an exported graph, or any patch from before subgraphs existed.
The DAW session itself stores the bundle, so a session never depends on a
file outside it.

**Save ▸ Export This Graph to a File…** writes just the graph you're in plus
the graphs it uses — the way to share or reuse one graph between projects
(bring it back in with **Subgraphs ▸ From File…**). **Rename This Graph…**
renames it everywhere (a name isn't part of the graph, so renaming never
makes a modified copy).

### The file format

A project bundle:

```json
{
  "format": "gallium-project",
  "version": 2,
  "name": "My Patch",
  "root": {
    "id": "main", "name": "My Patch",
    "nodes": [
      { "id": "osc-1", "type": "Oscillator", "properties": { "waveform": "saw", "frequency": "midi" } },
      { "id": "subgraph-1", "type": "Subgraph", "properties": { "graph": "tone", "cutoff": 0.3 } },
      { "id": "out-1", "type": "AudioOutput" }
    ],
    "connections": [
      { "from": "osc-1.Out", "to": "subgraph-1.In" },
      { "from": "subgraph-1.Out", "to": "out-1.Left" }
    ]
  },
  "graphs": {
    "tone": {
      "format": "gallium-graph", "version": 2,
      "id": "tone", "name": "Tone", "draft": false,
      "nodes": [
        { "id": "graph-input-1", "type": "GraphInput", "properties": { "name": "In", "default": 0, "order": 0 } },
        { "id": "filter-1", "type": "Filter", "properties": { "filtertype": "lowpass" } },
        { "id": "graph-output-1", "type": "GraphOutput", "properties": { "name": "Out", "order": 0 } }
      ],
      "connections": [
        { "from": "graph-input-1.Out", "to": "filter-1.Audio In" },
        { "from": "filter-1.Out", "to": "graph-output-1.In" }
      ],
      "macros": [
        { "id": "macro-1", "name": "Cutoff", "color": "#4fa3e0", "value": 0.5,
          "targets": [ { "node": "filter-1", "input": "Cutoff", "min": 200, "max": 8000 } ] }
      ]
    }
  }
}
```

- `root` and every entry in `graphs` use the ordinary graph schema (see
  [Text format](#text-format)), plus `x`/`y` positions.
- A **Subgraph** node's `graph` is the id of the graph it uses (a key of
  `graphs`). Its other properties set its sockets by name, the same generic
  rule as every node — `"cutoff": 0.3` sets the Cutoff macro knob; connections
  and parent macros address sockets as `subgraph-1.Cutoff`.
- `"draft": true` marks a modified or unsaved graph (one owner only);
  `derivedfrom` names the saved graph a modified copy came from.
- In the folder form, `project.json` has the same shape with each `graphs`
  entry replaced by `{ "file": "graphs/<id>.json" }`, and each of those files
  is one `gallium-graph` object as above.
- Graph ids are file-name-safe slugs of the name (`Filter Bank` →
  `filter-bank`), separate from the name so renaming never breaks a reference.
- A graph that contains itself, directly or through other graphs, is rejected
  with an error naming the chain.

The text view (`{;}`) shows whichever graph you're in, in the plain graph
schema; Subgraph nodes in it refer to graphs by id, and Save & Apply inside a
subgraph rebuilds just that graph.

### How it runs

Subgraphs aren't run as black boxes. When the graph is compiled
(`NodeGraph::compile()`), every subgraph is flattened into the one
topologically sorted render order: a small input stage (resolves the Subgraph
node's sockets and writes them into the Graph Input nodes and macros inside),
then the inner nodes, then the Subgraph node itself (copies the Graph Outputs
out). Nothing else crosses the boundary, so:

- there's **no added latency** for going in or out of a subgraph;
- a **feedback loop** that leaves a subgraph, goes through a Delay in the
  parent and comes back in works exactly as it would with the nodes inline,
  and an undelayed loop is reported as a cycle, as usual;
- a subgraph output wired back into its own input is fine when nothing inside
  connects that input to that output.

When a Subgraph node's sockets change, the node is replaced by a new object
(same id) with every cable and value carried across, while the old one stays
alive in any render sequence the audio thread is still using — the same
publish-a-snapshot rule as every other structural edit (see
[Concurrency](#concurrency-the-part-the-old-version-got-wrong)). Code:
`Nodes/SubgraphNode.h`, `Nodes/GraphIONodes.h`, `Graph/Project.h` (library,
linking/forking, files), `Graph/GraphLibrary.h`, `Editor/GraphExplorer.h`,
`Editor/SubgraphNodeComponent.h`.

### Example

`vocoder_project.json` (and its `vocoder_project/` folder) is the 10-band
vocoder rebuilt with one saved **Vocoder Band** graph placed ten times. Each
band node has three knobs — **Center** (0–1 → 140 Hz–6.8 kHz, geometric),
**Sharpness** and **Smoothing** — and the top-level Band Sharpness / Smoothing
macros drive the matching knob on all ten. It renders the same audio as the
flat `vocoder.json` (checked to within 0.12%).

To change all ten bands at once: open any band and edit it (that band becomes a
modified copy), **Save ▸ Save Changes as a New Graph…** (say "Vocoder Band 2"),
then **Save ▸ Use This Graph Everywhere "Vocoder Band" Is Used**. Every band
switches to the new graph, keeping its own Center knob, the top-level macros
driving it, and its cables. (The same switch is in the Graphs panel: right-click
a saved graph ▸ **Replace Every Use With ▸**.)

## Text format

The **{;} | Graph** toggle (top-left of the graph editor) switches between
the canvas and a plain-text JSON view of the same graph. The intent: a
patch is just text, so it can be pasted, shared, hand-written, or generated
by an LLM from a plain description, not just built by clicking.

### Schema

```json
{
  "nodes": [
    { "id": "osc1", "type": "Oscillator", "properties": { "waveform": "sine", "frequency": 440 } },
    { "id": "out1", "type": "AudioOutput" }
  ],
  "connections": [
    { "from": "osc1.Out", "to": "out1.Left" },
    { "from": "osc1.Out", "to": "out1.Right" }
  ]
}
```

- **`nodes`** — each needs a unique `"id"` (any string) and a `"type"`
  (see the table below). `"properties"` is optional and node-type-specific.
- **`connections`** — each is `{"from": "<nodeId>.<OutputPortName>", "to": "<nodeId>.<InputPortName>"}`.
  Port names match what's shown on the node in the canvas ("Out", "Left",
  "Right", "Frequency", "A", "B", "Cutoff", "Resonance", "Audio In",
  "Pitch", ...).
- **`macros`** — optional; each entry is one macro knob and everything it
  drives. See [Macros](#macros) for what these are, and the dedicated
  schema below for the exact shape.
- **Node positions are not part of the format.** Saving from text view
  always lays every node out fresh in left-to-right layers by data-flow
  distance from its sources (`Graph/GraphText.cpp`'s
  `layoutNodesInLayers()`, the same general approach graphviz's own `dot`
  uses) — this is the "layout gets regenerated" behaviour the in-app
  warnings tell you about before you switch to text view and again before
  you save. The format describes the graph's *structure*, not its
  on-screen arrangement.

### Node types and their properties

| `"type"` | Properties |
|---|---|
| `"Oscillator"` | `waveform`: `sine` \| `saw` \| `square` \| `triangle`. `frequency`: a number, or `midi` (see below). `freqmode`: `hz` \| `bpm`. `syncstraight`/`synctriplet`/`syncdotted`: `true`/`false`, only consulted when `freqmode` is `bpm`. `followlivetempo`: `true`/`false` (default `false`) — see [Tempo sync](#tempo-sync). `poly`: `true`/`false` (default `false`) — see [Chords / polyphony](#chords--polyphony). |
| `"Constant"` | `value`: a number or `midi`, same format as every other InputPort-backed property in this table — though the editor's own UI only ever offers a plain number or a macro attachment for it (see [Macros](#macros)'s own note on why this node's `InputPort` exists in the first place); `midi` here is reachable only by hand-editing text. |
| `"AudioOutput"` | None (`left`/`right` accept a property too, per the generic rule below, but there's rarely a reason to). |
| `"AudioInput"` | None. Reads whatever your DAW has routed into Gallium's own input bus directly out to its `Left`/`Right` ports — see [Status](#status) for what that does and doesn't mean. |
| `"Math"` | `operation`: `add` \| `subtract` \| `multiply` \| `divide` \| `modulo` \| `power`. `a`, `b`: numbers or `midi`. |
| `"Filter"` | `filtertype`: `lowpass` \| `highpass` \| `bandpass`. `cutoff`, `resonance`: numbers or `midi`. `slope`: `6` \| `12` \| `18` \| `24` (dB/octave; default `12`) — a plain integer, not a string, and not settable via `midi` since it isn't an InputPort at all (see [Status](#status)). |
| `"Range"` | `log`: `true`/`false` (default `false`). `input`, `min`, `max`, `mid`: numbers or `midi` — `mid` is only consulted while `log` is `true`, but is always a real port on the node (settable and round-tripped either way, same as any other input). |
| `"Delay"` | `time`: number (interpretation depends on `timemode`) or `midi`. `timemode`: `ms` \| `bpm` \| `samples`. `syncstraight`/`synctriplet`/`syncdotted`: `true`/`false`, only consulted when `timemode` is `bpm`. `followlivetempo`: `true`/`false` (default `false`) — see [Tempo sync](#tempo-sync). |
| `"Feedback"` | `time`: a number of milliseconds (no `bpm`/`samples` modes, unlike `Delay`) or `midi`. `feedback`: a number in `[-0.98, 0.98]` or `midi` — clamped to that range regardless of what's given, even a hand-written value outside it. |
| `"Sampler"` | `speed`: number or `midi` (default `1.0` — the file's own natural speed; negative plays backwards). `start`, `end`: numbers 0..1 or `midi` (default `0.0`/`1.0` — the whole file; crop the file itself, not a filter on top of playback, identically regardless of every other property here — see [Status](#status)). `loop`: `true`/`false`. `midi`: `true`/`false` (Follow MIDI — both triggers playback and transposes `speed` around middle C). `poly`: `true`/`false` (only meaningful while `midi` is `true`). `gate`: `true`/`false` ("Only while held" — only meaningful while `midi` is `true`). `retrigger`: `true`/`false` ("Retrigger" — only meaningful while `midi` is `true` and `poly` is `false`). `file`: a path (rarely portable — see the note below); omitted entirely if no file has been loaded. |
| `"GraphInput"` | `name`: the socket's name on the Subgraph node using this graph. `default`: what it outputs when nothing feeds it (and a new Subgraph node's starting socket value). `order`: socket order (lower first). See [Subgraphs](#subgraphs). |
| `"GraphOutput"` | `name`, `order`: as for `GraphInput`. Its one input is `In`. |
| `"Subgraph"` | `graph`: the id of the graph it uses (from the project's `graphs`). Every other property sets a socket by name — Graph Input sockets and macro knobs alike. Needs a project file (see [Subgraphs](#subgraphs)); a plain graph pasted without one fails with a clear error. |
| `"Visualizer"` | `displaymode`: `oscilloscope` \| `spectrum` \| `vectorscope` (default `oscilloscope`; `spectrogram` is also accepted when reading, an alias for `spectrum`). `oscupdatehz`, `oscwindowms`, `oscdbrange`: Oscilloscope's three knobs (Hz, ms, dB gain). `specresolution` (512/1024/2048/4096), `specupdatehz`, `specdbrange`: Spectrum's three. `vecupdatehz`, `vecrange`, `vecsamplecount`: Vectorscope's three. See [Visualizer](#visualizer) for what each one does. |

**The generic rule behind most of these:** any property key that matches
one of the node's own input port names (lowercased, spaces/underscores/
hyphens stripped — so `"Audio In"` becomes `audioin`) sets that port's
value, exactly like dragging a slider on the node. This is why `frequency`,
`a`/`b`, `cutoff`/`resonance`, and `speed`/`start`/`end` above aren't
special-cased anywhere — they're just the input ports each of those node
types happens to have (see `Source/Nodes/*.h`, whatever's passed to
`addInput(...)` in each constructor). `waveform`, `operation`,
`filtertype`, `log`, `loop`, `gate`, `midi`, `poly`, `retrigger`, and
`file` are the only genuinely node-type-specific properties, since they're
plain member fields on those
node classes rather than ports.

**A Sampler's `file` is an absolute path**, resolved fresh every time the
patch is loaded — not embedded audio data, so the referenced file has to
still exist at that exact path for anything to actually play. A patch
shared with someone else, or opened on a different machine, has no way to
carry the file along with it; the node simply outputs silence (the same
as a freshly-created Sampler with nothing loaded yet) rather than failing
the whole parse when the path doesn't resolve. Same limitation any plugin
referencing external files by path has.

**Port property values** are either a plain JSON number (sets a constant),
or one of these strings for live MIDI control:

| Value | MIDI source |
|---|---|
| `"midi"` | Held note's frequency in Hz (the common case — e.g. Oscillator's `frequency`) |
| `"midi:note"` | Held note number (0-127) |
| `"midi:velocity"` | Note-on velocity, 0-1 |
| `"midi:pitchbend"` | Pitch bend, in semitones |
| `"midi:modwheel"` | Mod wheel (CC1), 0-1 |
| `"midi:pressure"` | Channel pressure, 0-1 |
| `"midi:cc7"` (any CC number) | That controller, 0-1 |

A port left out of `"properties"` entirely defaults to a constant `0`.

### Macro schema

```json
{
  "macros": [
    {
      "id": "macro-1",
      "name": "Wobble",
      "color": "#4fa3e0",
      "value": 0.35,
      "targets": [
        { "node": "filt", "input": "Cutoff", "min": 200, "max": 4000 },
        { "node": "lfo", "input": "Frequency", "min": 0.5, "max": 8 }
      ]
    }
  ]
}
```

- **`id`** — any unique string, same role as a node's own `"id"`.
- **`name`**, **`color`** — freely editable in the toolbar afterward;
  `color` is a plain `"#rrggbb"` string (no alpha — a macro's colour is
  always fully opaque).
- **`value`** — the knob's own current position, `0` to `1`.
- **`targets`** — one entry per parameter this macro drives. `node` and
  `input` name the target exactly like a connection's own `"to"` does
  (`"<nodeId>"` / `"<InputPortName>"`, matched the same case-insensitive
  way); `min`/`max` are that attachment's own range — the macro's `0..1`
  value maps linearly onto `[min, max]` independently for every target,
  so the same knob can drive a 200-4000Hz sweep on one parameter and a
  0.5-8Hz sweep on another simultaneously. A target naming a node or
  input that doesn't exist is a parse error, the same as an invalid
  connection.

### A fuller example

```json
{
  "nodes": [
    { "id": "lfo", "type": "Oscillator", "properties": { "waveform": "triangle", "frequency": 2 } },
    { "id": "sweep", "type": "Range", "properties": { "log": true, "min": 200, "max": 2000, "mid": 600 } },
    { "id": "osc", "type": "Oscillator", "properties": { "waveform": "saw", "frequency": "midi" } },
    { "id": "filt", "type": "Filter", "properties": { "filtertype": "lowpass", "cutoff": 800, "resonance": 0.4 } },
    { "id": "out", "type": "AudioOutput" }
  ],
  "connections": [
    { "from": "lfo.Out", "to": "sweep.Input" },
    { "from": "sweep.Out", "to": "filt.Cutoff" },
    { "from": "osc.Out", "to": "filt.Audio In" },
    { "from": "filt.Out", "to": "out.Left" },
    { "from": "filt.Out", "to": "out.Right" }
  ]
}
```

This one actually plays now that Filter and Range are both real DSP (see
[Status](#status)): an LFO modulating a filter's cutoff, an oscillator
tracking the held MIDI note, routed through the filter to the output.
`sweep` is doing real work here, not just decoration — `lfo.Out` on its
own only ever ranges from -1 to +1, and every value in that range sits
below `filt.Cutoff`'s own 20Hz floor (see Filter's own [Status](#status)
row), so connected directly it would pin the cutoff at exactly 20Hz for
the entire cycle, never actually sweeping anywhere;
`sweep` remaps that same -1..+1 swing into 200-2000Hz first, with `log:
true` so it sweeps with the same logarithmic feel as dragging a frequency
knob rather than a straight linear ramp. `filt`'s own `"cutoff": 800` and
its connection from `sweep` both apply at load, in that order, so the
connection wins immediately (see Filter's own [Status](#status) row for
why) — the `800` only becomes the active value again if that connection
is later removed via the editor.

Delay is real DSP, so this one actually plays — a straight (non-looping)
echo:

```json
{
  "nodes": [
    { "id": "osc", "type": "Oscillator", "properties": { "waveform": "sine", "frequency": "midi" } },
    { "id": "echo", "type": "Delay", "properties": { "time": 350 } },
    { "id": "out", "type": "AudioOutput" }
  ],
  "connections": [
    { "from": "osc.Out", "to": "echo.In" },
    { "from": "echo.Out", "to": "out.Left" },
    { "from": "echo.Out", "to": "out.Right" }
  ]
}
```

And a genuinely useful feedback echo — repeats that decay, rather than one
that either loops forever at full volume or can't blend in fresh input at
all. This is the complete pattern the [Feedback loops](#feedback-loops)
section describes in the abstract: Math sums the fresh oscillator signal
with the *previous* echo, scaled down by a feedback amount, before it goes
into the delay; the delay's output feeds both the audible output and back
into that feedback path:

```json
{
  "nodes": [
    { "id": "osc",  "type": "Oscillator", "properties": { "waveform": "sine", "frequency": 220 } },
    { "id": "mix",  "type": "Math", "properties": { "operation": "add" } },
    { "id": "echo", "type": "Delay", "properties": { "time": 350 } },
    { "id": "fb",   "type": "Math", "properties": { "operation": "multiply", "b": 0.4 } },
    { "id": "out",  "type": "AudioOutput" }
  ],
  "connections": [
    { "from": "osc.Out", "to": "mix.A" },
    { "from": "fb.Result", "to": "mix.B" },
    { "from": "mix.Result", "to": "echo.In" },
    { "from": "echo.Out", "to": "fb.A" },
    { "from": "echo.Out", "to": "out.Left" },
    { "from": "echo.Out", "to": "out.Right" }
  ]
}
```

`mix` and `fb → mix` is the cycle (`mix → echo → fb → mix`, going around);
it compiles because `echo` sits inside it — see
[Feedback loops](#feedback-loops) for exactly what that does and doesn't
buy you. `0.4` on `fb`'s `b` is the feedback amount: each repeat is 40% as
loud as the one before it, so the echoes decay rather than sustaining
forever (try `1.0` to hear why that matters, on headphones at a sane
volume) or vanish immediately (try `0.0`).

The same effect, built from `Feedback` instead, is the same four nodes
above collapsed into two, with no cycle in the graph at all:

```json
{
  "nodes": [
    { "id": "osc",  "type": "Oscillator", "properties": { "waveform": "sine", "frequency": 220 } },
    { "id": "echo", "type": "Feedback", "properties": { "time": 350, "feedback": 0.4 } },
    { "id": "out",  "type": "AudioOutput" }
  ],
  "connections": [
    { "from": "osc.Out", "to": "echo.In" },
    { "from": "echo.Out", "to": "out.Left" },
    { "from": "echo.Out", "to": "out.Right" }
  ]
}
```

Same `0.4` feedback amount, same decaying repeats, sample-accurate rather
than picking up the plain-`Delay` version's up-to-one-block latency — but
also no way to reach `fb`'s `1.0` footgun above: `feedback` is clamped to
`[-0.98, 0.98]` no matter what's written here.

### Error handling

`parseGraphFromText()` (`Graph/GraphText.cpp`) never mutates anything
outside itself — it builds entirely into a fresh, private `NodeGraph` and
only returns it on complete success. `GraphEditorPanel::performSave()` is
the only place that ever commits a parse result into the live graph, and
only when `success` is true, which is what guarantees a bad paste leaves
the running patch exactly as it was: invalid JSON, an unknown node type or
port name, a duplicate id, a dangling connection reference, or a second
Audio Out node all produce a specific error message (shown under the text
editor) and change nothing.

## Saving and loading

> **Since subgraphs:** the host session and **Save ▸ Save Project…** now store
> a *project* — the top-level graph plus every graph its Subgraph nodes use —
> and Save Project writes it both as one bundle file and as a folder with one
> file per graph. Load still reads every older single-graph patch. See
> [Subgraphs › Saving](#saving) for the layouts and the format; everything
> below still describes how each individual graph is stored inside them.

**`getStateInformation`/`setStateInformation` are fully implemented** —
a host project save captures the whole patch (every node, its settings,
its connections, every macro and what it's attached to, *and* where
everything sits on the canvas), and reloading that project — or loading
a saved preset back onto a patch that's since been rearranged — puts it
all back exactly as it was, positions included.

**This is a genuinely separate format from the hand-editable text view's
own** (`Graph/GraphState.h`, not `Graph/GraphText.h`), built as a thin
wrapper around it rather than a parallel reimplementation: `GraphState`
calls `GraphText`'s own `serializeGraphToText`/`parseGraphFromText` for
everything about what nodes/connections/macros exist, then layers a
handful of extra per-node JSON fields (`x`, `y`, and, for a resizable
node type, `editorwidth`/`editorheight`) on top for position — see
`Graph/GraphState.h`'s own comment for why position specifically doesn't
belong in the text format itself (the same reasoning `serializeGraphToText`'s
own header comment already gives — a hand-edited/pasted graph regenerates
layout fresh on purpose) but does belong in plugin state, where the whole
point is that a reloaded patch looks exactly like it did when it was
saved, not just behaves the same.

**The container is plain UTF-8 JSON text, not `MemoryBlock`'s binary-first
API directly** — `getStateInformation` writes it via
`juce::MemoryOutputStream::writeString`, `setStateInformation` reads it
back via `juce::MemoryInputStream::readString`, matching the same
string-in-a-block idiom most JUCE plugins already use for exactly this.
A state blob that fails to parse (corrupted, or from something else
entirely) leaves the current graph untouched rather than half-applying
whatever did parse — `setStateInformation` checks `ParsedGraphResult::success`
before touching `graph` at all, the same guarantee `performSave()`
already gives the text-mode Save button.

**If the editor happens to already be open** when a different preset or
project loads into a running instance (the less common case — state is
far more often restored *before* the plugin UI has ever been shown, e.g.
loading a saved project, where nothing further is needed since a
freshly-opened canvas already reads whatever's currently in `graph`),
`setStateInformation` finds it via `AudioProcessor::getActiveEditor()`
and calls `GalliumAudioProcessorEditor::refreshFromGraph()` — which just
delegates to `GraphEditorPanel::refreshFromGraph()`, the same node-canvas/
macro-toolbar refresh (and, if the text view happened to be showing,
switch back to Node mode) `performSave()` already does for its own
in-panel edits, factored out so both paths share it.

**Macro values are also automatable now**, separately from this section's
own scope -- see [Host automation](#host-automation) for the full design.
The two are complementary, not overlapping: this section covers a saved
project's own snapshot of every current value (including a macro's),
while host automation covers a DAW's automation *lanes* actually driving
one live during playback. A restored macro's saved value survives that
handoff correctly -- `PluginProcessor::setStateInformation()` reconciles
each macro's host parameter slot immediately after loading, which also
pushes the just-restored value into that parameter, rather than leaving
it to be silently overwritten by the parameter's own stale value on the
very next audio block.

**New/Load/Save, in the toolbar** (`Editor/GraphEditorPanel`, next to the
Node/Graph toggle) do the same kind of thing as the above, but as an
explicit, user-initiated file on disk rather than the host's own project
save -- useful for sharing a patch, or keeping your own library of them
independent of any particular DAW project. **Load and Save go through
`Graph/GraphState.h`'s own `serializeGraphState`/`parseGraphState`** --
the same position-and-macro-slot-preserving format the host-driven path
above uses, not `Graph/GraphText.h`'s plain, structure-only one -- so a
saved `.json` file round-trips exactly like a saved project does: node
layout and macro-to-host-parameter assignments included, not just which
nodes exist and how they're wired. **New** clears the graph down to a
single, unconnected Audio Out node -- the exact same starting point the
plugin itself opens with, since both go through the same shared
`Graph/DefaultPatch.h` function rather than two hand-written copies that
could drift apart. **New and Load both confirm first** (replacing the
whole graph either way, unlike Save, which only ever adds a file) --
the same `ConfirmationOverlay` used elsewhere in this panel, extended
with a single-button `showMessage()` variant for the load-failed/
save-failed case specifically, rather than reaching for `juce::AlertWindow`
for the first time anywhere in this codebase on a feature where getting
an unfamiliar system-dialog API wrong would block the whole thing --
see `ConfirmationOverlay.h`'s own comment on why that reasoning already
applied to the confirm/cancel case it was originally built for.

## Adding a new node type

1. Write `Source/Nodes/YourNode.h`/`.cpp`, following the shape of any
   existing node — call `addInput(...)`/`addOutput(...)` in the
   constructor, implement `process(const BlockContext&)`.
2. Add it to `NodeType` and to the `switch`es in `Source/Graph/NodeTypes.cpp`
   (`nodeTypeToString`, `nodeTypeToIdentifier`, `nodeTypeFromIdentifier`,
   `createNode`).
3. Add a case for it in `Graph/GraphText.cpp`'s `identifyNodeType()`, and,
   if it has any properties beyond its ports, in `applyNodeProperty()` /
   `serializeGraphToText()` — see [Text format](#text-format) for the
   pattern (most of this is free: any input port is automatically settable
   by name with no extra code).
4. Add it to the `types` list in `Editor/NodeGraphEditor.cpp`'s
   `showAddNodeMenu()` — easy to miss, since every step above is enough
   for the node to work correctly in a hand-written or pasted text patch;
   this one's specifically what makes it reachable from the canvas's own
   right-click "add node" menu.
5. Add the two files to `Source/CMakeLists.txt`.

Nothing else in the engine needs to know about the new node type.

If your node has an input that should only be reachable some of the time
(RangeNode's `Mid`, only relevant with Log checked) rather than always,
keep the `InputPort` itself permanent — added once in the constructor,
never added or removed afterward, so a stored `InputPort&` reference can
never outlive the object it points to. Override
`Editor/NodeComponent::getVisibleInputCount()` in your own NodeComponent
subclass instead, returning a shorter prefix count while it should stay
hidden (it must be your node's *last* input — nothing here supports
hiding one in the middle and renumbering the ones after it), and clear
`mode`/`sourceNode`/`sourceOutputIndex` on that port directly when hiding
it, the same way `NodeGraph::disconnect()` itself would, so
`NodeGraphCanvas` never tries to draw a cable to a port that no longer
has a reserved position in your layout. See `RangeNode.h` and
`RangeNodeComponent.cpp` for the only current example of this end to end.

If a parameter's slider should be macro-linkable (see [Macros](#macros)),
use `Editor/MacroLinkableSlider` in place of a plain `juce::Slider` --
construct it with `(yourNode.yourInput, linkController)`, where
`linkController` comes from a `MacroLinkController&` parameter your own
`NodeComponent` subclass's constructor accepts and `NodeComponentFactory`
passes through (see `FilterNodeComponent`/`RangeNodeComponent`/
`FeedbackNodeComponent` for the pattern). Everything else -- drag-to-attach, the on-slider range bar,
live value tracking, disabling while connected/MIDI-driven -- comes for
free, *provided* the slider's own `getValue()`/range represents a single
continuous quantity in the units your `process()` actually interprets a
resolved value as. If your node has a mode where the same slider
switches to something else entirely (the way Oscillator's `freqSlider`
and Delay's `timeSlider` become a discrete step *index* in BPM mode,
rather than Hz/ms directly), call `setMacroLinkingAllowed(false)`
whenever that mode is active and `forceDetach()` on every actual mode
change -- see `OscillatorNodeComponent`/`DelayNodeComponent` for the
pattern, and [Macros](#macros) for the full reasoning on why both calls
are needed and why `forceDetach()` specifically must only ever be called
from a genuine user action (a mode-toggle's own `onChange`), never from
whatever function reads the node's current mode to configure the slider
for display -- that function also runs once at construction, and
force-detaching there would silently destroy a valid macro attachment
loaded from a saved patch the instant the editor opened.

## Roadmap

Roughly in the order they'd unblock the most:

- **Duplicating a node in place** — a delete button on every node and
  Ctrl+C/Ctrl+V of the current selection both exist now (see
  [The node canvas](#the-node-canvas)), but there's no single-gesture
  "duplicate this node right where it is" shortcut yet; copy/paste is the
  closest equivalent today.
- **File import/export for the text format** — done; see the toolbar's
  **New**/**Load**/**Save** buttons (`Editor/GraphEditorPanel.cpp`),
  backed by `Graph/GraphState.h`'s `serializeGraphState`/`parseGraphState`.
- **A built-in Unison mode** — `OscillatorNode::detuneInput` (see its own
  header comment) covers *static* detune between separately-patched
  oscillator layers today — e.g. three saws, each independently `Poly`'d,
  each with its own fixed cents offset. A genuine single-node "Voices" +
  "Spread" unison, spawning several sub-voices per held note internally,
  is a bigger feature: it means rethinking what `maxPolyVoices`' fixed
  pool of 8 actually budgets once each note wants several voices at
  once (hold a 4-note chord at 3-voice unison and that's 12 physical
  voices against a pool of 8), not just adding a parameter.
- **Stereo panning** — there's no Pan node or per-voice stereo
  positioning anywhere in Gallium today; everything stereo is either
  genuinely dual-channel (explicit `Left`/`Right` ports throughout) or
  mono duplicated equally to both sides. Worth pairing with the Unison
  item above eventually — spreading detuned voices across the stereo
  field is a large part of what makes unison sound wide in most synths,
  and `Detune` alone doesn't get you there.
- **JSON error locations in the text editor** — `parseGraphFromText`'s
  errors are currently shown as plain text below the editor; `juce::JSON::parse`'s
  `Result` includes line/column info that isn't surfaced yet (e.g. by
  moving the caret or highlighting the offending line).
- **Constant expressions** for input ports (e.g. typing `2 * 440` instead of
  a bare number) — `InputPort`'s constant mode is a single float today; a
  small expression parser slots in without changing anything else.
- **Sample-accurate MIDI** — `MidiState` currently resolves once per block;
  a note starting mid-block is heard from the start of the next block.
  Worth revisiting once the graph is doing anything where that's audible.
- **Whole-graph polyphony** — every other node is still deliberately
  monophonic (last-note-priority); only `Oscillator`'s own `Poly` mode is
  polyphonic today, entirely self-contained (see
  [Chords / polyphony](#chords--polyphony)), not something a `Filter` or
  `Delay` downstream of it participates in. Genuine whole-graph
  polyphony — a chord that stays a chord through a per-voice filter
  envelope, say — likely means running N instances of (part of) the
  graph per voice, which remains a real design question of its own
  rather than a small addition.
- Band-limited oscillator waveforms (PolyBLEP or similar) — the naive
  saw/square/triangle here will alias at higher frequencies.
