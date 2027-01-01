#include "OscillatorNode.h"
#include "../Graph/MidiState.h"
#include "../Graph/TempoSync.h"
#include "../Graph/TransportState.h"
#include "../Graph/WavetableLibrary.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gallium
{

namespace
{
    /** Whether an input has one value for the whole of a piece. */
    bool isSteady (const InputPort& in) noexcept
    {
        const auto mode = in.mode.load (std::memory_order_relaxed);
        const auto* macro = mode == InputSourceMode::macro ? in.macroSource.load (std::memory_order_acquire) : nullptr;
        return mode != InputSourceMode::connection && ! (macro != nullptr && macro->signalActive.load (std::memory_order_relaxed));
    }
}

OscillatorNode::OscillatorNode (juce::String nodeId)
    : Node (std::move (nodeId), "Oscillator"),
      midiInput (addMidiInput()),
      frequencyInput (addInput ("Frequency")),
      detuneInput (addInput ("Detune")),
      phaseInput (addSignalInput ("Phase")),
      volumeInput (addInput ("Volume")),
      startPhaseInput (addInput ("Start Phase")),
      tablePositionInput (addInput ("WT Position")),
      tableBlendInput (addInput ("WT Blend")),
      spreadInput (addInput ("Spread")),
      widthInput (addInput ("Width")),
      blendInput (addInput ("Blend")),
      tableSpreadInput (addInput ("WT Spread")),
      phaseSpreadInput (addInput ("Phase Spread")),
      warpInputs { &addInput ("Warp 1"), &addInput ("Warp 2"), &addInput ("Warp 3"), &addInput ("Warp 4") },
      audioOutput (addOutput ("Out", SignalKind::audio))
{
    frequencyInput.constantValue = 440.0f;
    volumeInput.constantValue = 1.0f;
    tableBlendInput.constantValue = 1.0f;
    spreadInput.constantValue = defaultSpread;
    widthInput.constantValue = defaultWidth;
    blendInput.constantValue = defaultBlend;
    phaseSpreadInput.constantValue = defaultPhaseSpread;
    phaseInput.otherName = "FM";
    // detuneInput and startPhaseInput both deliberately left at InputPort's
    // own base default (0.0f) -- 0 cents / phase 0 are already each
    // one's correct "no effect" value, so there's nothing to override
    // here the way frequencyInput needs.
}

void OscillatorNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);
    midiFrequency.setSize (1, juce::jmax (1, newMaxBlockSize), false, true, false);
    scan.prepare (newMaxBlockSize);
}

void OscillatorNode::reset()
{
    phase = 0.0;
    gateEnvelope = 0.0;
    monoEnv = {};
    monoWasHeld = false;
    monoLastNote = -1;

    for (auto& v : voices)
    {
        v.noteNumber = -1;
        v.held = false;
        v.phase = 0.0;
        v.gateEnvelope = 0.0;
        v.env = {};
    }
    for (auto& s : stolen)
        s.fade = 0.0f;
    push = {};
    scan.reset();
    warping.left.clear();
    warping.right.clear();
    warping.fresh = true;
    warping.restarts = false;
    warping.seamLeft = 0;
    warping.last = {};
    if (auto* crowd = crowdMade.load (std::memory_order_acquire))
    {
        crowd->playing = false;
        crowd->startsAfresh = true;
    }
}

void OscillatorNode::setUnison (int copies)
{
    copies = juce::jlimit (1, Unison::maxCopies, copies);
    if (copies > 1 && ownedCrowd == nullptr)
    {
        // The same every time a patch is opened, and different for every Oscillator and voice.
        ownedCrowd = std::make_unique<Crowd> ((juce::int64) ((juce::uint64) id.hashCode64() + (juce::uint64) variation * 0x9E3779B97F4A7C15ull));
        crowdMade.store (ownedCrowd.get(), std::memory_order_release);
    }
    unisonCopies.store (copies, std::memory_order_relaxed);
}

OscillatorNode::Crowd* OscillatorNode::crowdFor (const BlockContext& ctx, bool sounding) noexcept
{
    auto* crowd = crowdMade.load (std::memory_order_acquire);
    if (crowd == nullptr)
        return nullptr;

    const int copies = getUnison();
    const bool possible = getFrequencyMode() == FrequencyMode::hz && ctx.numSamples <= Crowd::longest;
    if (! possible || (copies == 1 && ! crowd->playing))
    {
        if (std::exchange (crowd->playing, false))
            leave (*crowd);
        return nullptr;
    }

    crowd->phaseSpread = phaseSpreadInput.resolve (ctx)[0];
    if (std::exchange (crowd->startsAfresh, false))
    {
        crowd->unison.start (crowd->mono, phase, crowd->phaseSpread, copies);
        crowd->unison.jump();
        crowd->playing = true;
    }
    else if (! std::exchange (crowd->playing, true))
    {
        // Turned up just now: what's sounding goes on as the middle copy.
        crowd->unison.takeOver (crowd->mono, phase, copies);
        for (size_t v = 0; v < voices.size(); ++v)
            if (voices[v].noteNumber >= 0)
                crowd->unison.takeOver (crowd->voices[v], voices[v].phase, copies);
        for (size_t v = 0; v < stolen.size(); ++v)
            if (stolen[v].fade > 0.0f)
                crowd->unison.takeOver (crowd->stolen[v], stolen[v].voice.phase, copies);
        if (sounding)
            crowd->unison.startFromOne (copies);
        else
            crowd->unison.jump();
    }

    Unison::Settings s;
    s.copies = copies;
    s.spacing = getSpacing();
    s.stack = getStack();
    s.spread = spreadInput.resolve (ctx);
    s.width = widthInput.resolve (ctx);
    s.blend = blendInput.resolve (ctx);
    s.tables = tableSpreadInput.resolve (ctx);
    const auto& plan = crowd->unison.plan (s, ctx.numSamples, ctx.sampleRate);

    for (auto* sum : { &crowd->left, &crowd->right })
        juce::FloatVectorOperations::clear (sum->data(), ctx.numSamples);
    for (auto* sum : { &crowd->leftHalves, &crowd->rightHalves })
        for (int i = 0; i < ctx.numSamples; ++i)
            (*sum)[(size_t) i][0] = (*sum)[(size_t) i][1] = 0.0;
    if (plan.wide && ! std::exchange (crowd->wasWide, true))
    {
        crowd->unison.rightDown = push.halfBand; // both sides go on from where the one was
        warping.right = warping.left;
    }
    crowd->wasWide = plan.wide;
    return crowd;
}

void OscillatorNode::leave (const Crowd& crowd) noexcept
{
    phase = crowd.mono.phase[0];
    for (size_t v = 0; v < voices.size(); ++v)
        voices[v].phase = crowd.voices[v].phase[0];
    for (size_t v = 0; v < stolen.size(); ++v)
        stolen[v].voice.phase = crowd.stolen[v].phase[0];
}

void OscillatorNode::addNote (Crowd& crowd, Unison::Note& note, const Playing& playing, double sampleRate, bool silent) noexcept
{
    const bool pushed = playing.pushed;
    const auto& unison = crowd.unison;
    const auto& plan = unison.getPlan();
    const auto* place = unison.places (note);
    const auto further = [&] (size_t k, float spread) { return k < (size_t) unison.getCopies() ? 0.5f * place[k] * spread : 0.0f; };
    std::array<double, Unison::maxCopies> ratio {}, after {};
    unison.ratios (note, plan.stretches[0].spread, ratio);

    for (int n = 0; n < plan.count; ++n)
    {
        const auto& s = plan.stretches[(size_t) n];
        const bool moves = ! juce::exactlyEqual (s.spread, s.spreadAfter);
        if (moves)
            unison.ratios (note, s.spreadAfter, after);
        const double perSample = 1.0 / (s.to - s.from);

        for (size_t k = 0; k < (size_t) plan.copies; ++k)
        {
            const float leftStep = s.leftStep[k], rightStep = s.rightStep[k];
            float left = s.left[k], right = s.right[k];
            const bool heard = ! silent && (left > 0.0f || right > 0.0f || leftStep > 0.0f || rightStep > 0.0f);
            double r = ratio[k], at = note.phase[k];
            const double ratioStep = moves ? (after[k] - ratio[k]) * perSample : 0.0;

            // Runs along the stretch with `wave` playing each sample.
            const auto run = [&] (auto&& wave)
            {
                for (int i = s.from; i < s.to; ++i)
                {
                    const double increment = juce::jlimit ((double) minHz, (double) maxHz, crowd.hz[(size_t) i] * r) / sampleRate;
                    wave (i, at, increment);
                    left += leftStep;
                    right += rightStep;
                    r += ratioStep;
                    at += increment;
                    if (at >= 1.0)
                        at -= std::floor (at);
                }
            };
            const auto put = [&] (int i, float v)
            {
                v *= crowd.level[(size_t) i];
                crowd.left[(size_t) i] += v * left;
                if (plan.wide)
                    crowd.right[(size_t) i] += v * right;
            };

            if (! heard)
            {
                run ([] (int, double, double) {});
            }
            else if (playing.warped)
            {
                Playing p = playing;
                const float tablesStep = (float) ((s.tablesAfter - s.tables) * perSample);
                run ([&] (int i, double phase01, double increment)
                {
                    p.further = further (k, s.tables + tablesStep * (float) (i - s.from));
                    const double level = (double) outputGain * (double) crowd.level[(size_t) i];
                    for (int half = 0; half < 2; ++half)
                        addWarped (p, i, half, phase01, increment, pushed ? crowd.steps[(size_t) i][half] : Push::Step(), sampleRate,
                                   level * left, plan.wide ? level * right : 0.0, warping);
                });
            }
            else if (! pushed && playing.w == Waveform::wavetable && playing.table != nullptr && playing.scan->isStill()
                     && juce::exactlyEqual (s.tables, s.tablesAfter))
            {
                // The usual case, and the one that has to be quick: only the phase moves.
                const float where = playing.scan->getFurther (*playing.table, s.from, further (k, s.tables));
                Wavetable::Place found;
                double foundFor = -1.0;
                run ([&] (int i, double phase01, double increment)
                {
                    if (! juce::exactlyEqual (increment, foundFor))
                        playing.table->find (found, where, Wavetable::harmonicsFor (foundFor = increment, sampleRate));
                    put (i, outputGain * found.play (phase01));
                });
            }
            else if (pushed || playing.w == Waveform::custom || playing.w == Waveform::wavetable)
            {
                Playing p = playing;
                const float tablesStep = (float) ((s.tablesAfter - s.tables) * perSample);
                run ([&] (int i, double phase01, double increment)
                {
                    p.further = further (k, s.tables + tablesStep * (float) (i - s.from));
                    if (! pushed)
                        return put (i, sampleWave (p, i, phase01, increment, sampleRate));
                    for (int half = 0; half < 2; ++half)
                    {
                        const double v = (double) pushedHalf (p, i, phase01, increment, half, crowd.steps[(size_t) i][half], sampleRate) * crowd.level[(size_t) i];
                        crowd.leftHalves[(size_t) i][half] += v * left;
                        if (plan.wide)
                            crowd.rightHalves[(size_t) i][half] += v * right;
                    }
                });
            }
            else if (playing.w == Waveform::saw)
            {
                run ([&] (int i, double phase01, double increment) { put (i, outputGain * bandlimited::saw (phase01, increment, bandlimited::amountFor (increment * sampleRate))); });
            }
            else if (playing.w == Waveform::sine)
            {
                run ([&] (int i, double phase01, double) { put (i, outputGain * quick::sine (phase01)); });
            }
            else
            {
                run ([&] (int i, double phase01, double increment) { put (i, sampleWave (playing, i, phase01, increment, sampleRate)); });
            }
            note.phase[k] = at;
        }
        if (moves)
            ratio = after;
    }
}

void OscillatorNode::finishCrowd (Crowd& crowd, int numSamples, const float* volume, const Playing& playing) noexcept
{
    const bool wide = crowd.unison.getPlan().wide;
    if (playing.warped)
    {
        if (warping.restarts)
        {
            push.halfBand.startDownAt (warping.left.startFlat());
            crowd.unison.rightDown.startDownAt (warping.right.startFlat());
        }
        for (int i = 0; i < numSamples; ++i)
        {
            const double* l = warping.left.get (2 * i);
            const double* r = warping.right.get (2 * i);
            crowd.left[(size_t) i] = (float) push.halfBand.down ({ l[0], l[1] });
            if (wide)
                crowd.right[(size_t) i] = (float) crowd.unison.rightDown.down ({ r[0], r[1] });
        }
        warping.left.next (2 * numSamples);
        warping.right.next (2 * numSamples);
    }
    else if (playing.pushed)
        for (int i = 0; i < numSamples; ++i)
        {
            crowd.left[(size_t) i] = (float) push.halfBand.down (crowd.leftHalves[(size_t) i]);
            if (wide)
                crowd.right[(size_t) i] = (float) crowd.unison.rightDown.down (crowd.rightHalves[(size_t) i]);
        }

    for (int side = 0; side < (wide ? 2 : 1); ++side)
    {
        const float* from = side == 0 ? crowd.left.data() : crowd.right.data();
        float* to = wide ? audioOutput.sides.getWritePointer (side) : audioOutput.buffer.getWritePointer (0);
        if (volume != nullptr)
            juce::FloatVectorOperations::multiply (to, from, volume, numSamples);
        else
            juce::FloatVectorOperations::copy (to, from, numSamples);
    }
    if (wide)
        audioOutput.mixSides (numSamples);
    else
        audioOutput.setMono();

    if (crowd.unison.isOver())
    {
        crowd.playing = false;
        leave (crowd);
    }
}

float OscillatorNode::renderSample (Waveform w, double phase01, double increment, float amount) noexcept
{
    float raw = 0.0f;

    switch (w)
    {
        case Waveform::sine:
            raw = (float) std::sin (phase01 * juce::MathConstants<double>::twoPi);
            break;

        case Waveform::saw:
            raw = bandlimited::saw (phase01, increment, amount);
            break;

        case Waveform::square:
            raw = bandlimited::square (phase01, increment, amount);
            break;

        case Waveform::triangle:
            raw = bandlimited::triangle (phase01, increment, amount);
            break;

        case Waveform::custom:
        case Waveform::wavetable:
            break; // played from tables -- see sampleWave()
    }

    return raw * outputGain; // see outputGain's own comment in OscillatorNode.h
}

float OscillatorNode::pushedWave (const Playing& p, int i, double phase01, double increment, Push::Step step, double sampleRate) noexcept
{
    phase01 += step.by;
    phase01 -= std::floor (phase01);

    // Band-limited for how fast the phase is really moving just now, which can
    // be backwards. Past half a cycle per sample there's nothing left of it.
    const double moving = juce::jlimit (-0.5, 0.5, increment + step.moved);
    if (p.w == Waveform::custom || p.w == Waveform::wavetable)
        return sampleWave (p, i, phase01, std::abs (moving), sampleRate);
    return renderSample (p.w, phase01, moving, p.w == Waveform::sine ? 0.0f : bandlimited::amountFor (juce::jmax (increment, std::abs (moving)) * sampleRate));
}

// -- Warps -----------------------------------------------------------------------------

OscillatorNode::WarpModes OscillatorNode::unpackWarps (juce::uint32 packed) noexcept
{
    WarpModes modes {};
    for (size_t i = 0; i < modes.size(); ++i)
    {
        const int m = (int) ((packed >> (4 * i)) & 15u);
        if (m == 0 || m >= Warps::numModes)
            break;
        modes[i] = (Warps::Mode) m;
    }
    return modes;
}

void OscillatorNode::setWarps (const WarpModes& modes) noexcept
{
    juce::uint32 packed = 0;
    for (size_t i = 0; i < modes.size() && modes[i] != Warps::Mode::none; ++i)
        packed |= (juce::uint32) modes[i] << (4 * i);
    warpModes.store (packed, std::memory_order_relaxed);
}

int OscillatorNode::getNumWarps() const noexcept
{
    const auto modes = getWarps();
    return (int) (std::find (modes.begin(), modes.end(), Warps::Mode::none) - modes.begin());
}

int OscillatorNode::getShownWarps (Warps::Chain& chain) const noexcept
{
    const auto modes = getWarps();
    int count = 0;
    for (; count < Warps::most && modes[(size_t) count] != Warps::Mode::none; ++count)
    {
        const float amount = warpInputs[(size_t) count]->getShown().now;
        chain[(size_t) count] = Warps::Stage::make (modes[(size_t) count], std::isfinite (amount) ? amount : 0.0f);
    }
    return count;
}

bool OscillatorNode::startWarping (const BlockContext& ctx, const Playing& playing) noexcept
{
    auto& w = warping;
    const auto packed = ctx.numSamples <= Warping::longest ? warpModes.load (std::memory_order_relaxed) : 0;
    const auto modes = unpackWarps (packed);
    w.count = (int) (std::find (modes.begin(), modes.end(), Warps::Mode::none) - modes.begin());
    const auto before = std::exchange (w.modes, packed);
    const bool fresh = std::exchange (w.fresh, false), changed = before != packed || fresh;
    w.restarts = changed && ! fresh;
    if (changed && w.count == 0)
    {
        w.left.clear();
        w.right.clear();
    }
    if (w.count == 0)
        return false;

    const int n = ctx.numSamples;
    std::array<std::array<float, (size_t) Warping::longest>, (size_t) Warps::most> values;
    std::array<bool, (size_t) Warps::most> moves {};
    w.still = true;
    for (size_t k = 0; k < (size_t) w.count; ++k)
    {
        auto& in = *warpInputs[k];
        const float* from = in.resolve (ctx);
        auto& amount = w.amounts[k];
        const auto clean = [] (float v) { return std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 0.0f; };
        if (isSteady (in))
        {
            // Set by hand or by automation, it glides there.
            const float v = clean (from[0]);
            if (changed)
                amount = { v, v, 0.0f, 0 };
            else if (! juce::exactlyEqual (v, amount.target))
            {
                amount.target = v;
                amount.left = juce::jmax (1, (int) (0.01 * ctx.sampleRate));
                amount.step = (v - amount.now) / (float) amount.left;
            }
            moves[k] = amount.left > 0;
            for (int i = 0; i < n; ++i)
            {
                if (amount.left > 0)
                    amount.now = --amount.left == 0 ? amount.target : amount.now + amount.step;
                values[k][(size_t) i] = amount.now;
            }
        }
        else
        {
            // A cable is followed, as fast as the wave can be bent without a click.
            const float most = (float) (1000.0 / ctx.sampleRate);
            if (changed)
                amount.now = clean (from[0]);
            for (int i = 0; i < n; ++i)
            {
                const float was = amount.now;
                amount.now += juce::jlimit (-most, most, clean (from[i]) - was);
                moves[k] = moves[k] || ! juce::exactlyEqual (was, amount.now);
                values[k][(size_t) i] = amount.now;
            }
            amount.target = amount.now;
            amount.left = 0;
        }
        w.still = w.still && ! moves[k];
    }
    for (size_t k = 0; k < (size_t) w.count; ++k)
    {
        Warps::Stage stage;
        for (int i = 0; i < (w.still ? 1 : n); ++i)
        {
            if (i == 0 || moves[k])
                stage = Warps::Stage::make (modes[k], values[k][(size_t) i]);
            w.chains[(size_t) i][k] = stage;
        }
    }

    // How far off centre it ends up, which would only thump as a note starts. As long as nothing moves, nor does that.
    const float position = playing.w == Waveform::wavetable && playing.table != nullptr ? playing.scan->getLast() : 0.0f;
    const bool same = ! changed && w.still && w.wasStill && w.centred == playing.w && w.centredOn == (const void*) (playing.w == Waveform::custom ? (const void*) playing.custom : playing.table)
                          && juce::exactlyEqual (position, w.centredAt);
    w.wasStill = w.still;
    w.centred = playing.w;
    w.centredOn = playing.w == Waveform::custom ? (const void*) playing.custom : playing.table;
    w.centredAt = position;
    const float dc = same ? w.dcAfter : (float) centreOf (playing, n - 1, w.at (n - 1), w.count, ctx.sampleRate);
    w.dcBefore = changed ? dc : w.dcAfter;
    w.dcAfter = dc;
    w.perSample = 1.0f / (float) n;
    return true;
}

double OscillatorNode::centreOf (const Playing& p, int i, const Warps::Chain& chain, int count, double sampleRate) noexcept
{
    // The average of a few points all the way round, put right for where between them it jumps.
    constexpr int points = 64;
    constexpr double speed = 1.0 / points;
    const bool edges = p.w == Waveform::saw || p.w == Waveform::square;
    const auto wave = [&] (double at) { return warpedWave (p, i, chain, count, { at, speed, false }, 1.0, sampleRate); };
    double sum = 0.0;
    for (int k = 0; k < points; ++k)
    {
        const double at = (k + 0.5) * speed;
        sum += wave (at);
        Warps::forEachJump (chain, count, { at, speed, false }, edges, p.w == Waveform::square,
                            [&] (double since, double before, double after) { sum += (since - 0.5) * (wave (after) - wave (before)); });
    }
    return sum * speed;
}

void OscillatorNode::mendSeam (int numSamples, double sampleRate) noexcept
{
    auto& w = warping;
    const bool stereo = audioOutput.isStereo();
    const int length = juce::jmax (1, (int) (0.005 * sampleRate));
    const auto side = [&] (int k) { return stereo ? audioOutput.sides.getWritePointer (k) : audioOutput.buffer.getWritePointer (0); };
    if (std::exchange (w.restarts, false))
    {
        for (int k = 0; k < 2; ++k)
            w.seam[(size_t) k] = w.last[(size_t) k] - side (k)[0];
        w.seamLeft = length;
    }
    if (w.seamLeft > 0)
    {
        const int faded = juce::jmin (numSamples, w.seamLeft);
        for (int k = 0; k < (stereo ? 2 : 1); ++k)
            for (int i = 0; i < faded; ++i)
                side (k)[i] += w.seam[(size_t) k] * (float) (w.seamLeft - i) / (float) length;
        w.seamLeft -= faded;
        if (stereo)
            audioOutput.mixSides (numSamples);
    }
    for (int k = 0; k < 2; ++k)
        w.last[(size_t) k] = side (k)[numSamples - 1];
}

double OscillatorNode::waveAt (const Playing& p, int i, const Warps::Place& at, double per, double sampleRate) noexcept
{
    if (at.silent)
        return 0.0;

    // Past half a cycle a sample there's nothing left of it.
    const double speed = std::abs (at.speed), left = juce::jlimit (0.0, 1.0, (0.5 - speed) * 10.0), x = juce::jlimit (0.0, 1.0, at.at);
    switch (p.w)
    {
        case Waveform::sine:      return left * (double) quick::sine (x);
        case Waveform::saw:       return left * (2.0 * x - 1.0);
        case Waveform::square:    return x < 0.5 ? left : -left;
        case Waveform::triangle:  return left * (4.0 * std::abs (x - 0.5) - 1.0);
        case Waveform::custom:
            if (p.uneven && p.custom != nullptr)
                return left * (double) p.custom->sampleSmoothly (x, per * speed);
            break;
        case Waveform::wavetable:
            if (p.uneven && p.table != nullptr)
                return left * (double) p.scan->playSmoothly (*p.table, i, x, Wavetable::harmonicsFor (per * speed, sampleRate), p.further);
            break;
    }
    // No more harmonics than it has room for without them: they spread as they're bent.
    return left > 0.0 ? left * (double) sampleWave (p, i, x, per * speed, sampleRate) / (double) outputGain : 0.0;
}

void OscillatorNode::addWarped (const Playing& p, int i, int half, double phase01, double increment, Push::Step step, double sampleRate,
                                double left, double right, Warping& to) const noexcept
{
    // Ahead by as much as the corrections and the way back down make it late, or with
    // something in FM, as late as that is.
    constexpr double ahead = 0.5 * Warps::Line::early + HalfBand::downDelay;
    Warps::Place at;
    at.at = Warps::wrapped (phase01 + (0.5 * half + (p.pushed ? -HalfBand::upDelay : ahead)) * increment + step.by);
    at.speed = juce::jlimit (-0.5, 0.5, 0.5 * increment + step.moved);

    const auto& chain = to.at (i);
    const double n = (double) bandlimited::amountFor (increment * sampleRate);
    const auto wave = [&] (double where) { return warpedWave (p, i, chain, to.count, { where, at.speed, false }, 2.0, sampleRate); };
    const int place = 2 * i + half;
    const bool edge = p.w == Waveform::saw || p.w == Waveform::square || p.w == Waveform::triangle, middle = edge && p.w != Waveform::saw;
    bool jumps;
    const double v = waveAt (p, i, Warps::through (chain, to.count, at, edge, middle, jumps), 2.0, sampleRate) - n * (double) (to.dcBefore + (to.dcAfter - to.dcBefore) * to.perSample * ((float) i + 0.5f * (float) half));
    to.left.add (place, v * left);
    if (! juce::exactlyEqual (right, 0.0))
        to.right.add (place, v * right);

    if (jumps && n > 0.0)
        Warps::forEachJump (chain, to.count, at, edge, middle, [&] (double since, double before, double after)
        {
            const double apart = at.speed > 0.0 ? Warps::beside : -Warps::beside, was = wave (before), is = wave (after);
            const double stepBefore = was - wave (Warps::wrapped (before - apart)), stepAfter = wave (Warps::wrapped (after + apart)) - is;
            const double height = n * ((is - stepAfter) - (was + stepBefore)), turn = n * (stepAfter - stepBefore) * at.speed / apart;
            if (std::abs (height) + std::abs (turn) < 1.0e-5)
                return;
            to.left.jump (place, since, height * left, turn * left);
            if (! juce::exactlyEqual (right, 0.0))
                to.right.jump (place, since, height * right, turn * right);
        });
}

void OscillatorNode::finishWarped (float* out, int numSamples) noexcept
{
    if (warping.restarts)
        push.halfBand.startDownAt (warping.left.startFlat());
    for (int i = 0; i < numSamples; ++i)
    {
        const double* halves = warping.left.get (2 * i);
        out[i] = (float) push.halfBand.down ({ halves[0], halves[1] });
    }
    warping.left.next (2 * numSamples);
}

void OscillatorNode::setCustomWave (const CustomWave::Shape& shape)
{
    customShape = shape;
    customSet = true;
    ++customVersion;
    customTables.publish (CustomWave::buildTables (shape));
}

bool OscillatorNode::loadTable (const juce::File& file)
{
    const auto sound = sounds::open (file);
    if (sound == nullptr || wavetables::from (sound) == nullptr)
        return false;
    const auto reference = sounds::referenceTo (sounds::Kind::wavetable, file, sound);
    setTable (reference.toString(), reference.inPack);
    return true;
}

void OscillatorNode::setTable (const juce::String& name, bool inPack)
{
    tableWaves = juce::var();
    tableFile = nullptr;
    tableInPack = inPack;
    tableName = name;
    if (! inPack && wavetables::isBuiltIn (name))
    {
        table.publish (wavetables::builtIn (name));
        return;
    }

    auto reference = sounds::Reference::fromString (name, inPack);
    const auto sound = sounds::fetch (sounds::Kind::wavetable, reference);
    tableName = reference.toString();
    tableInPack = reference.inPack;
    tableFile = sound;
    table.publish (wavetables::from (sound));
}

bool OscillatorNode::setTableWaves (const juce::var& lists)
{
    auto made = wavetables::fromLists (lists);
    if (made == nullptr)
        return false;
    tableName = {};
    tableInPack = false;
    tableFile = nullptr;
    tableWaves = lists;
    table.publish (std::move (made));
    return true;
}

void OscillatorNode::setOwnTable (const float* waves, int numWaves, const juce::String& name)
{
    const auto file = sounds::fromContents (wavetables::toWav (waves, numWaves));
    setTable (sounds::Reference { name + ".wav", file->id, false }.toString(), false);
}

void OscillatorNode::shareTableFrom (const OscillatorNode& other)
{
    tableName = other.tableName;
    tableInPack = other.tableInPack;
    tableFile = other.tableFile;
    tableWaves = other.tableWaves;
    if (auto shared = other.table.get(); shared != table.get())
        table.publish (std::move (shared));
}

float OscillatorNode::getShownTablePosition() const
{
    const auto playing = table.get();
    if (playing == nullptr)
        return 0.0f;
    const float played = shownPosition.load (std::memory_order_relaxed);
    const auto isStill = [] (const InputPort& in) { return in.mode.load() == InputSourceMode::constant || in.mode.load() == InputSourceMode::macro; };
    if (played >= 0.0f && ! (isStill (tablePositionInput) && isStill (tableBlendInput)))
        return juce::jmin (played, (float) (playing->getNumWaves() - 1));
    return WavetableScan::settled (tablePositionInput.getShown().now, tableBlendInput.getShown().now, playing->getNumWaves());
}

float OscillatorNode::centsToRatio (float cents) noexcept
{
    return std::pow (2.0f, cents / 1200.0f);
}

void OscillatorNode::process (const BlockContext& ctx)
{
    // Wired to a MIDI In: play its notes, through a context whose `midi`
    // is that MIDI In's (filtered) state rather than the whole stream.
    if (const auto* notes = midiInput.midiSource())
    {
        BlockContext local = ctx;
        local.midi = notes;
        render (local, true);
    }
    else
    {
        render (ctx, false);
    }
    mendSeam (ctx.numSamples, ctx.sampleRate);
}

void OscillatorNode::render (const BlockContext& ctx, bool notesFromSocket)
{
    // Published unconditionally, before anything else below might return
    // early, so the UI's live BPM-mode readout stays current even while
    // this oscillator happens to be silent (e.g. MIDI-follow with no note
    // currently held, see below) rather than freezing until sound resumes.
    const double liveBpm = ctx.transport != nullptr ? ctx.transport->bpm : 120.0;
    lastKnownBpm.store (liveBpm, std::memory_order_relaxed);
    hasRun.store (true, std::memory_order_relaxed);

    // When frequency is set to "follow the held MIDI note", 0 Hz (what
    // MidiState reports when nothing is held) is NOT the same as silence --
    // it just freezes the phase, so the oscillator keeps outputting whatever
    // sample it stopped on (a constant, audible DC-ish value). Since a
    // note-tracking oscillator has no reason to keep sounding once nothing
    // is held, mute in that specific case -- through gateEnvelope's own
    // short ramp (see this class's own header comment), not an instant
    // on/off. This is still not a general gate/envelope -- a Math-node
    // multiply against MidiState's velocity (already 0 once nothing's
    // held) is the more flexible general answer once a proper envelope/
    // gate node exists; see the Roadmap in
    // docs/dev/NOTES_BY_CLAUDE.md.
    const bool trackingMidiNote = notesFromSocket
        || (frequencyInput.mode.load (std::memory_order_relaxed) == InputSourceMode::midi
            && frequencyInput.midiType.load (std::memory_order_relaxed) == MidiSourceType::noteFrequencyHz);
    bool noteCurrentlyHeld = ctx.midi != nullptr && ctx.midi->isSounding(); // a voice's note keeps sounding through its release

    // The tables of a custom shape, or the wavetable, held for this block.
    const RealtimeShared<CustomWave::Tables>::ScopedRead waveTables (customTables);
    const RealtimeShared<Wavetable>::ScopedRead wavetable (table);
    Playing playing;
    playing.w = getWaveform();
    if (playing.w == Waveform::custom)
        playing.custom = waveTables.get();
    if (playing.w == Waveform::wavetable && wavetable)
    {
        scan.run (tablePositionInput.resolve (ctx), isSteady (tablePositionInput), tableBlendInput.resolve (ctx), isSteady (tableBlendInput),
                  wavetable->getNumWaves(), ctx.sampleRate, ctx.numSamples);
        shownPosition.store (scan.getLast(), std::memory_order_relaxed);
        playing.table = wavetable.get();
        playing.scan = &scan;
    }
    const FrequencyMode mode = getFrequencyMode();

    // Resolved here, before the Poly delegation below, so both paths share
    // the same values. Per sample when something drives Detune (a vibrato LFO, say), so it
    // moves smoothly and the same way at any host block size; worked out
    // once when it's a plain value.
    const float* detuneValues = detuneInput.resolve (ctx);
    const bool detuneVaries = detuneInput.mode.load (std::memory_order_relaxed) == InputSourceMode::connection;
    const float detuneCents = juce::jlimit (minDetuneCents, maxDetuneCents, detuneValues[0]);
    const float detuneRatio = centsToRatio (detuneCents);
    const float* detunePerSample = detuneVaries ? detuneValues : nullptr;

    // Poly: a completely separate rendering path -- see this class's own
    // header comment for exactly which combination of settings activates
    // it and why every other combination falls straight through to the
    // existing, single-voice path below unchanged. Bypasses
    // frequencyInput.resolve() entirely (it only ever has one value to
    // give, not a chord's worth) and never touches the single, shared
    // `phase`/`gateEnvelope` members the code below uses, only this
    // node's own separate per-voice state -- so neither path can leave
    // the other's state stale or inconsistent for whenever Poly is next
    // toggled. Checked *before* the mono early-exit just below, since
    // Poly needs to keep running its own voices' own release fades even
    // once nothing at all is held any more -- it handles that fast exit
    // entirely internally, on its own per-voice state, rather than
    // sharing this path's.
    // Volume: an Envelope wired here plays per note (see volumeInput).
    auto* volumeEnvelope = volumeInput.mode.load (std::memory_order_relaxed) == InputSourceMode::connection
                               ? dynamic_cast<EnvelopeNode*> (volumeInput.sourceNode.load (std::memory_order_relaxed)) : nullptr;
    const bool perNoteEnvelope = volumeEnvelope != nullptr && trackingMidiNote && ctx.midi != nullptr;
    const EnvelopeNode::Shape envShape = perNoteEnvelope ? volumeEnvelope->getShape() : EnvelopeNode::Shape();
    const float* volume = perNoteEnvelope ? nullptr : volumeInput.resolve (ctx);
    const bool pushed = phaseInput.mode.load (std::memory_order_relaxed) != InputSourceMode::constant
                        || ! juce::exactlyEqual (phaseInput.constantValue.load (std::memory_order_relaxed), 0.0f);
    const float* fm = pushed ? phaseInput.resolve (ctx) : nullptr;

    playing.pushed = pushed;
    {
        const auto warps = getWarps();
        playing.uneven = pushed || std::find (warps.begin(), warps.end(), Warps::Mode::bend) != warps.end();
    }
    playing.warped = startWarping (ctx, playing) && mode == FrequencyMode::hz;
    const bool warpedPlainly = warping.count > 0 && ! playing.warped; // an LFO, whose edges stay exact

    audioOutput.setMono(); // unless Unison makes it otherwise

    if (trackingMidiNote && mode == FrequencyMode::hz && getPolyMode() && ctx.midi != nullptr)
    {
        const bool sounding = std::any_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.noteNumber >= 0; });
        processPoly (ctx, playing, detuneRatio, detunePerSample, perNoteEnvelope ? volumeEnvelope : nullptr, perNoteEnvelope ? &envShape : nullptr, volume, fm, crowdFor (ctx, sounding));
        return;
    }
    auto* crowd = crowdFor (ctx, gateEnvelope > 0.0);

    // The single voice with its own envelope: keeps sounding (at the
    // note's pitch) until that envelope has released.
    bool envGate = false, envRetrigger = false, envSounding = false;
    if (perNoteEnvelope)
    {
        envGate = ctx.midi->isNoteHeld();
        const int note = ctx.midi->getCurrentNote();
        if (envGate)
            monoEnvFrequency = ctx.midi->getCurrentNoteFrequencyHz();
        envRetrigger = envGate && (! monoWasHeld || note != monoLastNote || ctx.midi->wasPressed (note));
        monoWasHeld = envGate;
        monoLastNote = envGate ? note : -1;
        envSounding = envGate || envRetrigger || monoEnv.stage != EnvelopeNode::Stage::idle;
        noteCurrentlyHeld = envSounding;
    }

    const bool gateShouldBeOpen = (! trackingMidiNote) || noteCurrentlyHeld;

    // Fully silent already, and staying that way -- the common case for a
    // MIDI-tracked oscillator with nothing held: the loop below skips the
    // waveform but still runs the phase on. (Stopping the phase instead
    // made the phase the next note starts from depend on where a piece
    // happened to begin, i.e. on the host's block size.) Anything still
    // fading out (gateEnvelope > 0) is not silent, so a release actually
    // gets to finish its ramp rather than being cut off exactly where the
    // old hard mute used to be, which is the discontinuity this whole
    // mechanism exists to remove.
    const bool silent = trackingMidiNote && ! noteCurrentlyHeld && gateEnvelope <= 0.0;
    if (silent)
        push = {};

    const float* freqHz = frequencyInput.resolve (ctx);
    if (notesFromSocket && ctx.midi != nullptr && midiFrequency.getNumSamples() >= ctx.numSamples)
    {
        // The note's frequency, exactly as Frequency set to follow MIDI gives it.
        juce::FloatVectorOperations::fill (midiFrequency.getWritePointer (0),
                                           perNoteEnvelope ? monoEnvFrequency : ctx.midi->getCurrentNoteFrequencyHz(), ctx.numSamples);
        freqHz = midiFrequency.getReadPointer (0);
    }
    float* out = audioOutput.buffer.getWritePointer (0);

    const double gateTarget = gateShouldBeOpen ? 1.0 : 0.0;
    const double gateIncrement = 1.0 / (gateRampSeconds * ctx.sampleRate);

    // Fixed-size stack arrays throughout: no allocation on the audio thread.
    double freqCandidates[TempoSync::maxCandidates];
    int numFreqCandidates = 0;
    bool useAnchoredDirect = false;
    float anchoredFreq = 0.0f;

    if (mode == FrequencyMode::bpm)
    {
        // Direct, no-search computation only applies to a plain on-node
        // constant with "Live tempo" off -- a connection or MIDI input has
        // no single "chosen length" to anchor to in the first place, and
        // gets the search-based path below regardless of the flag.
        const bool isConstantInput = frequencyInput.mode.load (std::memory_order_relaxed) == InputSourceMode::constant;
        useAnchoredDirect = isConstantInput && ! getFollowLiveTempo();

        if (useAnchoredDirect)
        {
            if (! hasAnchoredLength.load (std::memory_order_relaxed))
            {
                // Lazy one-time self-initialization: derive an anchor from
                // wherever the raw constant currently sits, snapped once
                // against a live-tempo candidate set. Covers e.g. a saved
                // patch being loaded and played before its editor has ever
                // been opened, where nothing else would have set an
                // anchor yet -- audio can run before any UI exists at all.
                double initDurations[TempoSync::maxCandidates];
                const int initN = TempoSync::collectDurationsInSeconds (
                    liveBpm, getSyncStraight(), getSyncTriplet(), getSyncDotted(), initDurations);

                double initCandidates[TempoSync::maxCandidates];
                int numInitCandidates = 0;
                for (int i = 0; i < initN; ++i)
                    if (initDurations[i] > 0.0)
                        initCandidates[numInitCandidates++] = 1.0 / initDurations[i];

                const double rawConstant = (double) frequencyInput.constantValue.load (std::memory_order_relaxed);
                const double snappedFreq = TempoSync::snapToNearest (rawConstant, initCandidates, numInitCandidates);
                const double derivedLength = (snappedFreq > 0.0 && liveBpm > 0.0) ? (liveBpm / (60.0 * snappedFreq)) : 1.0;

                anchoredLengthInQuarterNotes.store (derivedLength, std::memory_order_relaxed);
                hasAnchoredLength.store (true, std::memory_order_relaxed);
            }

            const double anchoredLength = anchoredLengthInQuarterNotes.load (std::memory_order_relaxed);
            anchoredFreq = anchoredLength > 0.0 ? (float) (liveBpm / (60.0 * anchoredLength)) : 0.0f;

            // While the DAW plays, the cycle lines up with the song: a 1/4
            // LFO restarts on every beat, a 1 bar one on every bar, however
            // the song was started or looped.
            if (ctx.transport != nullptr && ctx.transport->isPlaying && anchoredLength > 0.0 && ! trackingMidiNote)
            {
                // A position a hair either side of a whole cycle (from how
                // the host's position was added up) counts as exactly on
                // it, so the phase doesn't come out as 0.999999... once and
                // 0 another time.
                double cycles = ctx.transport->ppqPosition / anchoredLength;
                if (std::abs (cycles - std::round (cycles)) < 1.0e-9)
                    cycles = std::round (cycles);
                phase = cycles - std::floor (cycles);
            }
        }
        else
        {
            double durationsSeconds[TempoSync::maxCandidates];
            const int n = TempoSync::collectDurationsInSeconds (
                liveBpm, getSyncStraight(), getSyncTriplet(), getSyncDotted(), durationsSeconds);

            for (int i = 0; i < n; ++i)
                if (durationsSeconds[i] > 0.0)
                    freqCandidates[numFreqCandidates++] = 1.0 / durationsSeconds[i];
        }
    }

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        float effectiveFreq;

        if (mode == FrequencyMode::hz)
            effectiveFreq = juce::jlimit (minHz, maxHz, freqHz[i] * (detunePerSample != nullptr
                                                                         ? centsToRatio (juce::jlimit (minDetuneCents, maxDetuneCents, detunePerSample[i]))
                                                                         : detuneRatio));
        else if (useAnchoredDirect)
            effectiveFreq = anchoredFreq; // fixed for the whole block -- liveBpm and the anchor don't change mid-block
        else
            effectiveFreq = (float) TempoSync::snapToNearest ((double) freqHz[i], freqCandidates, numFreqCandidates);

        if (gateEnvelope < gateTarget)
            gateEnvelope = juce::jmin (gateTarget, gateEnvelope + gateIncrement);
        else if (gateEnvelope > gateTarget)
            gateEnvelope = juce::jmax (gateTarget, gateEnvelope - gateIncrement);

        float level = perNoteEnvelope
            ? EnvelopeNode::advance (monoEnv, envGate, i == 0 && envRetrigger, envShape, ctx.sampleRate)
            : volume[i];
        if (perNoteEnvelope && volumeEnvelope->isOffInPart())
            level = EnvelopeNode::unshaped (monoEnv, level, envGate, volumeEnvelope->getSwitching(), i, ctx.numSamples, ctx.sampleRate);
        const double increment = (double) effectiveFreq / ctx.sampleRate;
        if (crowd != nullptr)
        {
            // Every copy of it at once, below.
            crowd->hz[(size_t) i] = effectiveFreq;
            crowd->level[(size_t) i] = (float) gateEnvelope * level;
            if (fm != nullptr)
                push.next (fm[i], crowd->steps[(size_t) i]);
            if (i == ctx.numSamples - 1)
                lastEffectiveFrequencyHz.store (effectiveFreq, std::memory_order_relaxed);
            continue;
        }
        if (playing.warped)
        {
            if (! silent)
            {
                Push::Step steps[2];
                if (fm != nullptr)
                    push.next (fm[i], steps);
                const double gain = (double) outputGain * gateEnvelope * (double) level;
                for (int half = 0; half < 2; ++half)
                    addWarped (playing, i, half, phase, increment, steps[half], ctx.sampleRate, gain, 0.0, warping);
            }
            phase += increment;
            phase -= std::floor (phase);
            if (i == ctx.numSamples - 1)
                lastEffectiveFrequencyHz.store (effectiveFreq, std::memory_order_relaxed);
            continue;
        }
        const auto waveNow = [&]
        {
            if (warpedPlainly)
                return outputGain * (float) warpedWave (playing, i, warping.at (i), warping.count,
                                                        { Warps::wrapped (phase + (fm != nullptr ? Push::cycles (fm[i]) : 0.0)), increment, false }, 1.0, ctx.sampleRate);
            if (fm == nullptr)
                return sampleWave (playing, i, phase, increment, ctx.sampleRate);
            if (mode == FrequencyMode::bpm)
                return pushedWave (playing, i, phase, increment, push.step (Push::cycles (fm[i])), ctx.sampleRate);

            Push::Step steps[2];
            push.next (fm[i], steps);
            const double halves[2] = { pushedHalf (playing, i, phase, increment, 0, steps[0], ctx.sampleRate),
                                       pushedHalf (playing, i, phase, increment, 1, steps[1], ctx.sampleRate) };
            return (float) push.halfBand.down (halves);
        };
        out[i] = silent ? 0.0f : waveNow() * (float) gateEnvelope * level;

        phase += increment;
        phase -= std::floor (phase); // wrap back into [0, 1)

        if (i == ctx.numSamples - 1)
            lastEffectiveFrequencyHz.store (effectiveFreq, std::memory_order_relaxed);
    }

    if (playing.warped && crowd == nullptr)
        finishWarped (out, ctx.numSamples);

    if (mode == FrequencyMode::bpm && isFullRange())
        juce::FloatVectorOperations::multiply (out, 1.0f / outputGain, ctx.numSamples);

    if (crowd != nullptr)
    {
        addNote (*crowd, crowd->mono, playing, ctx.sampleRate, silent);
        phase = crowd->mono.phase[(size_t) Unison::middleOf (crowd->unison.getCopies())];
        finishCrowd (*crowd, ctx.numSamples, nullptr, playing);
    }
}

void OscillatorNode::fadeOutStolen (const Voice& voice, int limit) noexcept
{
    if (voice.noteNumber < 0 || voice.gateEnvelope <= 0.0)
        return;

    auto* slot = &stolen[0]; // a free one, or the one nearest its end
    for (int i = 0; i < limit; ++i)
        if (stolen[(size_t) i].fade < slot->fade)
            slot = &stolen[(size_t) i];
    slot->voice = voice;
    slot->fade = 1.0f;
    if (auto* crowd = crowdMade.load (std::memory_order_acquire); crowd != nullptr && crowd->playing)
        crowd->stolen[(size_t) (slot - stolen.data())] = crowd->voices[(size_t) (&voice - voices.data())];
}

void OscillatorNode::updatePolyVoices (const MidiState& midi, float initialPhase, int limit, int inUse) noexcept
{
    const auto playing = juce::Span<Voice> (voices.data(), (size_t) inUse);
    const auto available = juce::Span<Voice> (voices.data(), (size_t) limit);

    for (auto& v : playing)
        v.wasHeld = v.noteNumber >= 0 && v.held;

    // Mark whether each currently-assigned voice's own note is still
    // held -- process()/processPoly() handles the actual gate ramp and
    // only ever fully frees a voice (noteNumber -> -1) once that ramp
    // has completed, so releasing a note here never cuts its voice off
    // mid-fade; this just decides which direction each voice's own gate
    // should currently be heading, not how fast it gets there.
    const auto& heldNotes = midi.getHeldNotes();
    for (auto& v : playing)
        if (v.noteNumber >= 0)
            v.held = heldNotes.contains (v.noteNumber);

    // Assign: any held note that doesn't already have a voice needs one.
    for (const int note : heldNotes)
    {
        Voice* existing = nullptr;
        for (auto& v : playing)
        {
            if (v.noteNumber == note)
            {
                existing = &v;
                break;
            }
        }
        if (existing != nullptr)
        {
            // Sticky -- see this class's own header comment -- but a key
            // pressed again (while its voice was still releasing, or let go
            // and pressed within one block) starts its envelope again, from
            // where it is, on the same voice.
            const bool wasReleasing = ! existing->wasHeld;
            if (wasReleasing || midi.wasPressed (note))
            {
                existing->envRetrigger = true;
                existing->assignedAtCounter = ++voiceAssignCounter;
            }
            continue;
        }

        // A key gets a voice only as it goes down. One held without a voice
        // (more keys than voices) doesn't take one later: otherwise keys
        // without a voice would steal from each other on every call,
        // restarting notes over and over -- and how often would depend on
        // the host's block size.
        if (! midi.wasPressed (note))
            continue;

        Voice* target = nullptr;
        for (auto& v : available)
        {
            if (v.noteNumber < 0)
            {
                target = &v;
                break;
            }
        }

        // No genuinely free voice (one still finishing its own release
        // fade doesn't count as free -- see the Voice struct's own
        // comment): steal whichever one was assigned longest ago (lowest
        // assignedAtCounter) -- a standard, simple voice-stealing rule,
        // and the only one of these voices that isn't
        // still sounding a note someone's own finger is still holding
        // down right now.
        if (target == nullptr)
        {
            for (auto& v : available)
                if (target == nullptr || v.assignedAtCounter < target->assignedAtCounter)
                    target = &v;
        }

        fadeOutStolen (*target, limit);
        target->noteNumber = note;
        target->held = true;

        // Not a fixed 0 -- initialPhase, resolved by processPoly() from
        // startPhaseInput (see that input's own header comment). Unpatched,
        // startPhaseInput resolves to its own base default of 0.0, so this is
        // functionally identical to the original, always-0 behavior
        // unless something's actually been patched into Start Phase.
        target->phase = (double) initialPhase;
        if (auto* crowd = crowdMade.load (std::memory_order_acquire); crowd != nullptr && crowd->playing)
            crowd->unison.start (crowd->voices[(size_t) (target - voices.data())], (double) initialPhase, crowd->phaseSpread, getUnison());
        target->gateEnvelope = 0.0; // fresh fade-in -- see this class's own header comment
        target->envRetrigger = true; // its Volume envelope (if any) starts again, from where it is
        target->assignedAtCounter = ++voiceAssignCounter;
    }
}

void OscillatorNode::processPoly (const BlockContext& ctx, const Playing& playing, float detuneRatio, const float* detunePerSample,
                                  const EnvelopeNode* volumeEnvelope, const EnvelopeNode::Shape* voiceEnvelope, const float* volume, const float* fm, Crowd* crowd) noexcept
{
    jassert (ctx.midi != nullptr); // only ever called with a non-null ctx.midi -- see process()'s own guard

    // Resolved once here, not inside updatePolyVoices() itself -- see
    // that function's own comment on why -- and wrapped defensively into
    // [0, 1) regardless of what's actually connected, since startPhaseInput's
    // own comment documents that guarantee and renderSample() genuinely
    // relies on it (saw/triangle specifically produce out-of-range
    // output for a phase01 outside that range, not just a harmlessly
    // wrapped one). Same wrap std::floor() trick the running phase
    // accumulator itself already uses further down, extended to handle
    // negative inputs correctly too (e.g. -0.3 wraps to 0.7, not left
    // negative) the same way that accumulator's own wrap already does.
    const float rawPhase = startPhaseInput.resolve (ctx)[0];
    const float initialPhase = rawPhase - std::floor (rawPhase);

    const int limit = getPolyVoices();
    int inUse = maxPolyVoices;
    while (inUse > limit && voices[(size_t) inUse - 1].noteNumber < 0)
        --inUse;

    updatePolyVoices (*ctx.midi, initialPhase, limit, inUse);

    // Fast exit: no voice active or still fading out -- the common case
    // once nothing's held and every voice already finished its own
    // release fade in an earlier block. A voice still mid-fade keeps
    // noteNumber >= 0 until that fade completes (see the Voice struct's
    // own comment), so this correctly waits for that rather than cutting
    // it short the way the old, pre-click-guard version of this function
    // effectively did.
    bool anyVoiceActive = false;
    for (int v = 0; v < inUse && ! anyVoiceActive; ++v)
        anyVoiceActive = voices[(size_t) v].noteNumber >= 0;
    bool anyStolen = false;
    for (auto& s : stolen)
        anyStolen = anyStolen || s.fade > 0.0f;
    anyVoiceActive = anyVoiceActive || anyStolen;

    if (! anyVoiceActive)
    {
        push = {};
        warping.left.clear();
        warping.right.clear();
        audioOutput.buffer.clear (0, ctx.numSamples);
        return;
    }

    float* out = audioOutput.buffer.getWritePointer (0);
    const float pitchBendSemitones = ctx.midi->getPitchBendSemitones();
    const double gateIncrement = 1.0 / (gateRampSeconds * ctx.sampleRate);

    // Each active voice's own frequency, resolved once for this whole
    // block -- pitch bend (like every other MIDI-derived value in this
    // engine) is only ever resolved once per block, not sample-
    // accurately, so there's nothing to gain recomputing this per sample.
    // detuneRatio applies identically to every voice here.
    float voiceFreqHz[maxPolyVoices];
    for (int v = 0; v < inUse; ++v)
    {
        const int note = voices[(size_t) v].noteNumber;
        voiceFreqHz[(size_t) v] = note >= 0 ? MidiState::noteNumberToFrequencyHz (note, pitchBendSemitones) : 0.0f;
    }

    float stolenFreqHz[maxPolyVoices] {};
    if (anyStolen)
        for (size_t v = 0; v < stolen.size(); ++v)
            stolenFreqHz[v] = MidiState::noteNumberToFrequencyHz (stolen[v].voice.noteNumber, pitchBendSemitones);
    const float fadeStep = (float) (1.0 / (stolenFadeSeconds * ctx.sampleRate));

    // Adds one voice's wave for this sample, at `gain`, and moves it on: to
    // `sum`, or with something in FM to `halves`, at twice the sample rate.
    float sum = 0.0f;
    double halves[2];
    Push::Step steps[2];
    const auto addVoice = [&] (Voice& voice, int i, float freqHz, float gate, float gain)
    {
        const double increment = (double) juce::jlimit (minHz, maxHz, freqHz) / ctx.sampleRate;
        if (playing.warped)
            for (int k = 0; k < 2; ++k)
                addWarped (playing, i, k, voice.phase, increment, fm != nullptr ? steps[k] : Push::Step(), ctx.sampleRate,
                           (double) outputGain * (double) gate * (double) gain, 0.0, warping);
        else if (fm == nullptr)
            sum += sampleWave (playing, i, voice.phase, increment, ctx.sampleRate) * gate * gain;
        else
            for (int k = 0; k < 2; ++k)
                halves[k] += pushedHalf (playing, i, voice.phase, increment, k, steps[k], ctx.sampleRate) * gate * gain;

        voice.phase += increment;
        voice.phase -= std::floor (voice.phase); // wrap back into [0, 1)
    };

    // A voice's click guard and its copy of the Volume envelope, one sample on.
    const auto* envelopeSwitch = volumeEnvelope != nullptr && volumeEnvelope->isOffInPart() ? &volumeEnvelope->getSwitching() : nullptr;
    const auto advance = [&] (Voice& voice, int i)
    {
        // With a Volume envelope, the voice stays open until its envelope has released.
        const bool sounding = voice.held || (voiceEnvelope != nullptr && (voice.envRetrigger || voice.env.stage != EnvelopeNode::Stage::idle));
        const double gateTarget = sounding ? 1.0 : 0.0;
        if (voice.gateEnvelope < gateTarget)
            voice.gateEnvelope = juce::jmin (gateTarget, voice.gateEnvelope + gateIncrement);
        else if (voice.gateEnvelope > gateTarget)
            voice.gateEnvelope = juce::jmax (gateTarget, voice.gateEnvelope - gateIncrement);

        float env = 1.0f;
        if (voiceEnvelope != nullptr)
        {
            env = EnvelopeNode::advance (voice.env, voice.held, voice.envRetrigger, *voiceEnvelope, ctx.sampleRate);
            voice.envRetrigger = false;
            if (envelopeSwitch != nullptr)
                env = EnvelopeNode::unshaped (voice.env, env, voice.held, *envelopeSwitch, i, ctx.numSamples, ctx.sampleRate);
        }
        voice.level = env;
        return env;
    };

    // With Unison, a note at a time instead of a sample at a time: the same
    // notes at the same levels, each as all of its copies.
    if (crowd != nullptr)
    {
        if (fm != nullptr)
            for (int i = 0; i < ctx.numSamples; ++i)
                push.next (fm[i], crowd->steps[(size_t) i]);
        const auto setPitch = [&] (float hz)
        {
            for (int i = 0; i < ctx.numSamples; ++i)
                crowd->hz[(size_t) i] = hz * (detunePerSample != nullptr ? centsToRatio (juce::jlimit (minDetuneCents, maxDetuneCents, detunePerSample[i])) : detuneRatio);
        };
        for (int v = 0; v < inUse; ++v)
        {
            auto& voice = voices[(size_t) v];
            if (voice.noteNumber < 0)
                continue;
            setPitch (voiceFreqHz[(size_t) v]);
            for (int i = 0; i < ctx.numSamples; ++i)
            {
                const float env = advance (voice, i);
                crowd->level[(size_t) i] = (float) voice.gateEnvelope * env;
            }
            addNote (*crowd, crowd->voices[(size_t) v], playing, ctx.sampleRate, false);
        }
        for (size_t v = 0; v < stolen.size(); ++v)
        {
            auto& [voice, fade] = stolen[v];
            if (fade <= 0.0f)
                continue;
            setPitch (stolenFreqHz[v]);
            for (int i = 0; i < ctx.numSamples; ++i)
            {
                fade -= fadeStep;
                crowd->level[(size_t) i] = (float) voice.gateEnvelope * juce::jmax (0.0f, fade) * voice.level;
            }
            addNote (*crowd, crowd->stolen[v], playing, ctx.sampleRate, false);
        }
        finishCrowd (*crowd, ctx.numSamples, volume, playing);
    }
    else for (int i = 0; i < ctx.numSamples; ++i)
    {
        const float ratio = detunePerSample != nullptr
                              ? centsToRatio (juce::jlimit (minDetuneCents, maxDetuneCents, detunePerSample[i]))
                              : detuneRatio;
        sum = 0.0f;
        halves[0] = halves[1] = 0.0;
        if (fm != nullptr)
            push.next (fm[i], steps);

        for (int v = 0; v < inUse; ++v)
        {
            auto& voice = voices[(size_t) v];
            if (voice.noteNumber < 0)
                continue; // genuinely free -- contributes nothing, and its own phase deliberately isn't advanced while silent

            const float env = advance (voice, i);
            addVoice (voice, i, voiceFreqHz[(size_t) v] * ratio, (float) voice.gateEnvelope, env);
        }

        if (anyStolen)
            for (size_t v = 0; v < stolen.size(); ++v)
            {
                auto& [voice, fade] = stolen[v];
                if (fade <= 0.0f)
                    continue;

                fade -= fadeStep;
                const float gain = juce::jmax (0.0f, fade) * voice.level;
                addVoice (voice, i, stolenFreqHz[v] * ratio, (float) voice.gateEnvelope, gain);
            }

        if (playing.warped)
            continue;
        if (fm != nullptr)
            sum = (float) push.halfBand.down (halves);
        out[i] = sum * (volume != nullptr ? volume[i] : 1.0f); // unscaled by voice count -- see this class's own header comment
    }

    if (playing.warped && crowd == nullptr)
    {
        finishWarped (out, ctx.numSamples);
        if (volume != nullptr)
            juce::FloatVectorOperations::multiply (out, volume, ctx.numSamples);
    }

    // Fully free any voice that's finished fading out after its note was
    // released -- see the Voice struct's own comment on why this doesn't
    // happen immediately on release, and updatePolyVoices()'s own comment
    // on why a voice in this state still counts as "busy" for stealing
    // purposes until this actually runs.
    for (int v = 0; v < inUse; ++v)
        if (auto& voice = voices[(size_t) v]; ! voice.held && voice.gateEnvelope <= 0.0)
            voice.noteNumber = -1;
}

} // namespace gallium
