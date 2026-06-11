#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace EternityConst;

//==============================================================================
// UnifiedVoice — construction
//==============================================================================
UnifiedVoice::UnifiedVoice()
    : rng (std::random_device{}())
{
    phases.fill (0.0);
    std::memset (wt, 0, sizeof (wt));
}

void UnifiedVoice::prepare (double sampleRate,
                             const float wavetable[NUM_WT_FRAMES][WAVETABLE_SIZE]) noexcept
{
    sr = sampleRate;
    ampEg.sr  = sampleRate;
    filtEg.sr = sampleRate;

    std::memcpy (wt, wavetable, sizeof (wt));

    juce::dsp::ProcessSpec spec;
    spec.sampleRate       = sampleRate;
    spec.maximumBlockSize = 512;
    spec.numChannels      = 1;
    filter.prepare (spec);
    filter.reset();

    // Stagger initial phases so voices don't phase-cancel on unison
    std::uniform_real_distribution<double> d (0.0, 1.0);
    for (auto& ph : phases)
        ph = d (rng);

    lfoPhase   = 0.0;
    fmFeedback = 0.0f;
    dsCounter  = 0;
    dsHeld     = 0.0f;
}

//==============================================================================
// SynthesiserVoice interface
//==============================================================================
bool UnifiedVoice::canPlaySound (juce::SynthesiserSound*) { return true; }

void UnifiedVoice::startNote (int midiNoteNumber, float vel,
                               juce::SynthesiserSound*, int)
{
    midiNote    = midiNoteNumber;
    velocity    = vel;
    baseFreq    = static_cast<float> (juce::MidiMessage::getMidiNoteInHertz (midiNoteNumber));
    currentFreq = baseFreq;

    ampEg.noteOn();
    filtEg.noteOn();

    lfoPhase   = 0.0;
    fmFeedback = 0.0f;
    dsCounter  = 0;
}

void UnifiedVoice::stopNote (float, bool allowTailOff)
{
    ampEg.noteOff();
    filtEg.noteOff();
    if (!allowTailOff)
    {
        clearCurrentNote();
        filter.reset();
    }
}

void UnifiedVoice::pitchWheelMoved (int)  {}
void UnifiedVoice::controllerMoved (int, int) {}

//==============================================================================
// Private DSP helpers
//==============================================================================
float UnifiedVoice::readWT (int frame, float phase01) const noexcept
{
    const int f   = juce::jlimit (0, NUM_WT_FRAMES - 1, frame);
    const float idx  = phase01 * static_cast<float> (WAVETABLE_SIZE);
    const int   i0   = static_cast<int> (idx) % WAVETABLE_SIZE;
    const int   i1   = (i0 + 1) % WAVETABLE_SIZE;
    const float frac = idx - static_cast<float> (static_cast<int> (idx));
    return wt[f][i0] + frac * (wt[f][i1] - wt[f][i0]);
}

float UnifiedVoice::bitcrush (float sample, float bits) const noexcept
{
    if (bits >= 15.99f) return sample;
    const float levels = std::pow (2.0f, juce::jlimit (1.0f, 16.0f, bits));
    return std::round (sample * levels) / levels;
}

float UnifiedVoice::lfoTick() noexcept
{
    const double inc = static_cast<double> (params.lfoRate) / sr;
    lfoPhase += inc;
    if (lfoPhase >= 1.0) lfoPhase -= 1.0;

    const float p = static_cast<float> (lfoPhase);
    float out = 0.0f;

    switch (params.lfoShape)
    {
        case 0: out = std::sin (p * TWO_PI); break;
        case 1: out = (p < 0.5f) ? (4.0f * p - 1.0f) : (3.0f - 4.0f * p); break;
        case 2: out = 2.0f * p - 1.0f; break;
        case 3:
            if (p < static_cast<float> (inc)) lfoHeld = distBipolar (rng);
            out = lfoHeld;
            break;
        default: break;
    }
    return out;
}

//==============================================================================
// Primitive engine
//==============================================================================
float UnifiedVoice::renderPrimitive() noexcept
{
    const double inc = static_cast<double> (currentFreq) / sr;
    phases[0] += inc;
    if (phases[0] >= 1.0) phases[0] -= 1.0;

    const float p = static_cast<float> (phases[0]);
    float s = 0.0f;

    switch (params.primWave)
    {
        case 0: s = (p < 0.5f) ? 1.0f : -1.0f; break;
        case 1: s = 2.0f * p - 1.0f; break;
        case 2: s = (p < 0.5f) ? (4.0f * p - 1.0f) : (3.0f - 4.0f * p); break;
        case 3: s = distBipolar (rng); break;
        default: break;
    }

    s = bitcrush (s, params.primBits);

    if (params.primDnSamp > 1)
    {
        if (++dsCounter >= params.primDnSamp) { dsCounter = 0; dsHeld = s; }
        s = dsHeld;
    }
    return s;
}

//==============================================================================
// Additive engine
//==============================================================================
float UnifiedVoice::renderAdditive() noexcept
{
    const int numH = juce::jlimit (1, MAX_HARMONICS, params.addNumH);
    float sum = 0.0f;

    for (int h = 0; h < numH; ++h)
    {
        const int   n        = h + 1;
        const float evenness = (n % 2 == 0) ? 1.0f : 0.0f;
        float weight = 1.0f - std::abs (params.addEvenOdd - 0.5f) * 2.0f
                     * std::abs (evenness - (params.addEvenOdd > 0.5f ? 1.0f : 0.0f));
        weight = juce::jlimit (0.0f, 1.0f, weight + 0.5f);

        const float tiltGain = std::pow (static_cast<float> (n), params.addTilt / 6.0f);
        const float B        = params.addInharm * 0.0004f;
        const float stretch  = std::sqrt (1.0f + B * static_cast<float> (n * n));
        const float freq     = currentFreq * static_cast<float> (n) * stretch;

        if (freq >= static_cast<float> (sr * 0.5)) break;

        const double phInc = static_cast<double> (freq) / sr;
        phases[h] += phInc;
        if (phases[h] >= 1.0) phases[h] -= 1.0;

        sum += (weight * tiltGain / static_cast<float> (n))
             * std::sin (static_cast<float> (phases[h]) * TWO_PI);
    }
    return sum * std::sqrt (1.0f / static_cast<float> (numH));
}

//==============================================================================
// FM engine
//==============================================================================
float UnifiedVoice::renderFM() noexcept
{
    const double incC = static_cast<double> (currentFreq) / sr;
    const double inc1 = static_cast<double> (currentFreq * params.fmRat1) / sr;
    const double inc2 = static_cast<double> (currentFreq * params.fmRat2) / sr;

    phases[0] += incC; if (phases[0] >= 1.0) phases[0] -= 1.0;
    phases[1] += inc1; if (phases[1] >= 1.0) phases[1] -= 1.0;
    phases[2] += inc2; if (phases[2] >= 1.0) phases[2] -= 1.0;

    const float op1 = std::sin (static_cast<float> (phases[1]) * TWO_PI);
    const float op2 = std::sin (static_cast<float> (phases[2]) * TWO_PI);

    float carrier = 0.0f;

    switch (params.fmAlgo)
    {
        case 0:
            carrier = std::sin (static_cast<float> (phases[0]) * TWO_PI
                                + params.fmIdx1 * op1
                                + params.fmFeedAmt * fmFeedback);
            break;
        case 1:
            carrier = (std::sin (static_cast<float> (phases[0]) * TWO_PI + params.fmIdx1 * op1)
                     + std::sin (static_cast<float> (phases[0]) * TWO_PI + params.fmIdx2 * op2))
                    * 0.5f;
            break;
        case 2:
        {
            const float mod1 = std::sin (static_cast<float> (phases[1]) * TWO_PI
                                         + params.fmIdx2 * op2);
            carrier = std::sin (static_cast<float> (phases[0]) * TWO_PI
                                + params.fmIdx1 * mod1
                                + params.fmFeedAmt * fmFeedback);
            break;
        }
        default:
            carrier = std::sin (static_cast<float> (phases[0]) * TWO_PI);
            break;
    }

    fmFeedback = carrier;
    return carrier;
}

//==============================================================================
// Wavetable engine
//==============================================================================
float UnifiedVoice::renderWavetable() noexcept
{
    const double inc = static_cast<double> (currentFreq) / sr;
    phases[0] += inc;
    if (phases[0] >= 1.0) phases[0] -= 1.0;

    const float p      = static_cast<float> (phases[0]);
    const float fpos   = juce::jlimit (0.0f, static_cast<float> (NUM_WT_FRAMES - 1), params.wtPos);
    const int   frameA = static_cast<int> (fpos);
    const int   frameB = juce::jmin (frameA + 1, NUM_WT_FRAMES - 1);
    const float blend  = fpos - static_cast<float> (frameA);

    return readWT (frameA, p) + blend * (readWT (frameB, p) - readWT (frameA, p));
}

//==============================================================================
// Vector engine
//==============================================================================
float UnifiedVoice::renderVector() noexcept
{
    const double inc = static_cast<double> (currentFreq) / sr;
    phases[0] += inc;
    if (phases[0] >= 1.0) phases[0] -= 1.0;

    const float p = static_cast<float> (phases[0]);

    // Corner wavetable frames: A=Sine, B=Saw, C=Square, D=Hollow
    const float sA = readWT (0, p);
    const float sB = readWT (2, p);
    const float sC = readWT (3, p);
    const float sD = readWT (7, p);

    const float x  = juce::jlimit (0.0f, 1.0f, params.vecX);
    const float y  = juce::jlimit (0.0f, 1.0f, params.vecY);

    return sA * (1.0f - x) * (1.0f - y)
         + sB * x          * (1.0f - y)
         + sC * (1.0f - x) * y
         + sD * x          * y;
}

//==============================================================================
// Main render loop
//==============================================================================
void UnifiedVoice::renderNextBlock (juce::AudioBuffer<float>& output,
                                    int startSample, int numSamples)
{
    if (!ampEg.isActive()) return;

    // Sync ADSR params each block (control-rate is fine here)
    ampEg.attack  = juce::jmax (0.001f, params.ampA);
    ampEg.decay   = juce::jmax (0.001f, params.ampD);
    ampEg.sustain = params.ampS;
    ampEg.release = juce::jmax (0.001f, params.ampR);

    filtEg.attack  = juce::jmax (0.001f, params.filtA);
    filtEg.decay   = juce::jmax (0.001f, params.filtD);
    filtEg.sustain = params.filtS;
    filtEg.release = juce::jmax (0.001f, params.filtR);

    filter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);

    // Glide coefficient: 0 = instant, >0 = exponential lag
    const float glideCoeff = (params.glide > 0.0001f)
        ? std::exp (-1.0f / static_cast<float> (params.glide * sr))
        : 0.0f;

    float* const outL = output.getWritePointer (0) + startSample;
    float* const outR = (output.getNumChannels() > 1)
                        ? output.getWritePointer (1) + startSample
                        : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        // Glide
        currentFreq = currentFreq * glideCoeff + baseFreq * (1.0f - glideCoeff);

        // LFO
        const float lfoOut = lfoTick() * params.lfoDepth;

        // Apply LFO target modulation
        float savedFreq = currentFreq;
        float cutoffMod = 0.0f;

        switch (params.lfoTarget)
        {
            case 0: currentFreq *= (1.0f + lfoOut * 0.05f); break; // Pitch
            case 1: cutoffMod    = lfoOut; break;                   // Cutoff
            case 2: /* wtPos mod applied inside renderWavetable */ break;
            default: break;
        }

        // Engine dispatch
        float raw = 0.0f;
        switch (params.engineType)
        {
            case 0: raw = renderPrimitive();  break;
            case 1: raw = renderAdditive();   break;
            case 2: raw = renderFM();         break;
            case 3: raw = renderWavetable();  break;
            case 4: raw = renderVector();     break;
            default: raw = 0.0f; break;
        }

        currentFreq = savedFreq;

        // Filter
        const float filtEnvOut = filtEg.next();
        const float dynCutoff  = juce::jlimit (20.0f, 20000.0f,
            params.filtCutoff * (1.0f + params.filtEnvAmt * filtEnvOut)
                              * (1.0f + cutoffMod * 0.5f));

        filter.setCutoffFrequency (dynCutoff);
        filter.setResonance (juce::jlimit (0.0f, 0.99f, params.filtRes));

        raw = filter.processSample (0, raw);

        // Amp EG
        const float out = raw * ampEg.next() * velocity;

        outL[i] += out;
        if (outR != nullptr) outR[i] += out;
    }

    if (!ampEg.isActive())
    {
        clearCurrentNote();
        filter.reset();
    }
}

//==============================================================================
// GranularFX
//==============================================================================
void GranularFX::prepare (double sr, int /*maxBlock*/)
{
    sampleRate = sr;
    ringSize   = static_cast<int> (sr) * RING_SECONDS;
    ring.setSize (2, ringSize);
    ring.clear();
    reset();
}

void GranularFX::reset() noexcept
{
    ring.clear();
    writePos = 0;
    untilNext = 0.0f;
    for (auto& g : pool) g.active = false;
}

void GranularFX::spawnGrain (float size, float pos, float spray) noexcept
{
    for (auto& g : pool)
    {
        if (g.active) continue;

        const float sprayAmt = spray * 0.3f;
        const float p = juce::jlimit (0.0f, 1.0f,
                                      pos + dist (rng) * sprayAmt);

        g.pos      = p * static_cast<float> (ringSize);
        g.inc      = 1.0f;
        const int lenSamp = juce::jmax (1, static_cast<int> (size * sampleRate));
        g.envInc   = 1.0f / static_cast<float> (lenSamp);
        g.envPhase = 0.0f;
        g.panL     = 0.707f;
        g.panR     = 0.707f;
        g.active   = true;
        return;
    }
}

void GranularFX::process (juce::AudioBuffer<float>& buf,
                           float density, float size, float pos,
                           float spray, float mix)
{
    if (mix < 0.001f) return;

    const int numSamples = buf.getNumSamples();
    const int numCh      = buf.getNumChannels();

    // Capture input into ring buffer
    for (int i = 0; i < numSamples; ++i)
    {
        ring.setSample (0, writePos, buf.getSample (0, i));
        ring.setSample (1, writePos, numCh > 1 ? buf.getSample (1, i) : buf.getSample (0, i));
        writePos = (writePos + 1) % ringSize;
    }

    const float interval = (density > 0.0f)
        ? static_cast<float> (sampleRate / static_cast<double> (density))
        : 99999.0f;

    float* const outL = buf.getWritePointer (0);
    float* const outR = (numCh > 1) ? buf.getWritePointer (1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        untilNext -= 1.0f;
        if (untilNext <= 0.0f)
        {
            spawnGrain (size, pos, spray);
            untilNext += interval;
        }

        float sumL = 0.0f, sumR = 0.0f;
        for (auto& g : pool)
        {
            if (!g.active) continue;

            const int   idx  = static_cast<int> (g.pos) % ringSize;
            const float env  = 0.5f - 0.5f * std::cos (g.envPhase * TWO_PI);
            const float sL   = ring.getSample (0, idx) * env;
            const float sR   = ring.getSample (1, idx) * env;

            sumL += sL * g.panL;
            sumR += sR * g.panR;

            g.pos      += g.inc;
            g.envPhase += g.envInc;
            if (g.envPhase >= 1.0f) g.active = false;
        }

        outL[i] = outL[i] * (1.0f - mix) + sumL * mix;
        if (outR != nullptr) outR[i] = outR[i] * (1.0f - mix) + sumR * mix;
    }
}

//==============================================================================
// EternityAudioProcessor — constructor
// CRITICAL FOR FL STUDIO: BusesProperties must declare ONLY stereo output.
// No input bus. IS_SYNTH flag in CMake/Projucer handles MIDI routing.
//==============================================================================
EternityAudioProcessor::EternityAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    , m_apvts (std::make_unique<juce::AudioProcessorValueTreeState> (
                   *this, nullptr, "ETERNITY_1_0", buildLayout()))
{
    for (int f = 0; f < NUM_WT_FRAMES; ++f)
        buildWavetableFrame (f, wavetable[f], WAVETABLE_SIZE);

    synth.addSound (new EternitySound());
    for (int i = 0; i < MAX_VOICES; ++i)
        synth.addVoice (new UnifiedVoice());
}

//==============================================================================
// isBusesLayoutSupported
// FL Studio calls this during scanning with stereo-output / no-input layout.
// Must return true for that case or the plugin fails to load into the wrapper.
//==============================================================================
bool EternityAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // We are a synth: we only produce audio, never consume it.
    // Accept mono or stereo output. Reject anything else.
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() &&
        out != juce::AudioChannelSet::mono())
        return false;

    // Accept any input layout including disabled / empty — we ignore audio input.
    return true;
}

//==============================================================================
// Parameter layout
//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout
EternityAudioProcessor::buildLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto addF = [&] (const juce::ParameterID& id, const juce::String& name,
                     float lo, float hi, float def, float skew = 1.0f)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            id, name, juce::NormalisableRange<float> (lo, hi, 0.0f, skew), def));
    };

    auto addI = [&] (const juce::ParameterID& id, const juce::String& name,
                     int lo, int hi, int def)
    {
        layout.add (std::make_unique<juce::AudioParameterInt> (id, name, lo, hi, def));
    };

    auto addC = [&] (const juce::ParameterID& id, const juce::String& name,
                     juce::StringArray choices, int def)
    {
        layout.add (std::make_unique<juce::AudioParameterChoice> (id, name, choices, def));
    };

    auto addB = [&] (const juce::ParameterID& id, const juce::String& name, bool def)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (id, name, def));
    };

    addC (Pid::engineType, "Engine",
          juce::StringArray { "Primitive", "Additive", "FM", "Wavetable", "Vector" }, 0);

    addF (Pid::masterVol, "Master Vol", 0.0f,  1.0f, 0.80f);
    addF (Pid::glide,     "Glide",      0.0f,  2.0f, 0.00f, 0.3f);

    addF (Pid::ampA, "Amp A", 0.001f, 10.0f, 0.01f, 0.3f);
    addF (Pid::ampD, "Amp D", 0.001f, 10.0f, 0.30f, 0.3f);
    addF (Pid::ampS, "Amp S", 0.0f,    1.0f, 0.70f);
    addF (Pid::ampR, "Amp R", 0.001f, 10.0f, 0.50f, 0.3f);

    addF (Pid::filterCutoff, "Cutoff",    20.0f, 20000.0f, 8000.0f, 0.25f);
    addF (Pid::filterRes,    "Resonance",  0.0f,     0.99f,   0.10f);
    addF (Pid::filterEnv,    "Flt Env",   -1.0f,     1.0f,   0.00f);
    addF (Pid::filterA, "Flt A", 0.001f, 10.0f, 0.01f, 0.3f);
    addF (Pid::filterD, "Flt D", 0.001f, 10.0f, 0.30f, 0.3f);
    addF (Pid::filterS, "Flt S", 0.0f,    1.0f, 0.50f);
    addF (Pid::filterR, "Flt R", 0.001f, 10.0f, 0.50f, 0.3f);

    addC (Pid::primWave,   "Prim Wave",
          juce::StringArray { "Square", "Saw", "Triangle", "Noise" }, 2);
    addF (Pid::primBits,   "Prim Bits",   1.0f, 16.0f, 16.0f, 0.4f);
    addI (Pid::primDnSamp, "Prim DnSamp", 1, 32, 1);

    addI (Pid::addNumH,    "Harmonics",  1, MAX_HARMONICS, 16);
    addF (Pid::addTilt,    "Tilt",      -12.0f, 12.0f, 0.0f);
    addF (Pid::addInharm,  "Inharm",     0.0f,   1.0f, 0.0f, 0.5f);
    addF (Pid::addEvenOdd, "Even/Odd",   0.0f,   1.0f, 0.5f);

    addC (Pid::fmAlgo, "FM Algo",
          juce::StringArray { "2op Serial", "2op Parallel", "3op Serial" }, 0);
    addF (Pid::fmIdx1, "FM Idx1", 0.0f, 20.0f, 2.0f, 0.5f);
    addF (Pid::fmIdx2, "FM Idx2", 0.0f, 20.0f, 1.0f, 0.5f);
    addF (Pid::fmRat1, "FM Rat1", 0.0f, 16.0f, 2.0f, 0.6f);
    addF (Pid::fmRat2, "FM Rat2", 0.0f, 16.0f, 3.0f, 0.6f);
    addF (Pid::fmFeed,  "FM Feed", 0.0f,  1.0f, 0.0f);

    addF (Pid::wtPos, "WT Pos", 0.0f, static_cast<float> (NUM_WT_FRAMES - 1), 0.0f);
    addF (Pid::vecX,  "Vec X",  0.0f, 1.0f, 0.5f);
    addF (Pid::vecY,  "Vec Y",  0.0f, 1.0f, 0.5f);

    addF (Pid::lfoRate,  "LFO Rate",  0.01f, 20.0f, 2.0f, 0.4f);
    addF (Pid::lfoDepth, "LFO Depth", 0.0f,   1.0f, 0.0f);
    addC (Pid::lfoTarget, "LFO Target",
          juce::StringArray { "Pitch", "Cutoff", "WT Pos" }, 0);
    addC (Pid::lfoShape, "LFO Shape",
          juce::StringArray { "Sine", "Triangle", "Saw", "S&H" }, 0);

    addF (Pid::fxBits,   "FX Bits",   1.0f, 16.0f, 16.0f, 0.4f);
    addI (Pid::fxDnSamp, "FX DnSamp", 1, 32, 1);
    addF (Pid::fxDegMix, "Deg Mix",   0.0f,  1.0f,  0.0f);

    addB (Pid::fxGranOn,    "Gran On",    false);
    addF (Pid::fxGranDens,  "Gran Dens",  1.0f, 200.0f, 20.0f, 0.5f);
    addF (Pid::fxGranSize,  "Gran Size",  0.01f,  1.0f,  0.10f, 0.4f);
    addF (Pid::fxGranPos,   "Gran Pos",   0.0f,   1.0f,  0.50f);
    addF (Pid::fxGranSpray, "Gran Spray", 0.0f,   1.0f,  0.10f);
    addF (Pid::fxGranMix,   "Gran Mix",   0.0f,   1.0f,  0.50f);

    return layout;
}

//==============================================================================
// prepareToPlay
//==============================================================================
void EternityAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);

    for (int i = 0; i < synth.getNumVoices(); ++i)
    {
        if (auto* v = dynamic_cast<UnifiedVoice*> (synth.getVoice (i)))
            v->prepare (sampleRate, wavetable);
    }

    granular.prepare (sampleRate, samplesPerBlock);

    degDsHeld = 0.0f;
    degDsCnt  = 0;
}

void EternityAudioProcessor::releaseResources()
{
    synth.allNotesOff (0, false);
}

void EternityAudioProcessor::reset()
{
    synth.allNotesOff (0, false);
    granular.reset();
    degDsHeld = 0.0f;
    degDsCnt  = 0;
}

//==============================================================================
// readParamsFromAPVTS — reads all raw parameter values in one place
//==============================================================================
VoiceParams EternityAudioProcessor::readParamsFromAPVTS() const noexcept
{
    VoiceParams p;
    auto get = [this] (const juce::ParameterID& id) -> float
    {
        return m_apvts->getRawParameterValue (id.getParamID())->load();
    };

    p.engineType  = static_cast<int> (get (Pid::engineType));
    p.ampA        = get (Pid::ampA);
    p.ampD        = get (Pid::ampD);
    p.ampS        = get (Pid::ampS);
    p.ampR        = get (Pid::ampR);
    p.filtCutoff  = get (Pid::filterCutoff);
    p.filtRes     = get (Pid::filterRes);
    p.filtEnvAmt  = get (Pid::filterEnv);
    p.filtA       = get (Pid::filterA);
    p.filtD       = get (Pid::filterD);
    p.filtS       = get (Pid::filterS);
    p.filtR       = get (Pid::filterR);
    p.glide       = get (Pid::glide);
    p.primWave    = static_cast<int> (get (Pid::primWave));
    p.primBits    = get (Pid::primBits);
    p.primDnSamp  = static_cast<int> (get (Pid::primDnSamp));
    p.addNumH     = static_cast<int> (get (Pid::addNumH));
    p.addTilt     = get (Pid::addTilt);
    p.addInharm   = get (Pid::addInharm);
    p.addEvenOdd  = get (Pid::addEvenOdd);
    p.fmAlgo      = static_cast<int> (get (Pid::fmAlgo));
    p.fmIdx1      = get (Pid::fmIdx1);
    p.fmIdx2      = get (Pid::fmIdx2);
    p.fmRat1      = get (Pid::fmRat1);
    p.fmRat2      = get (Pid::fmRat2);
    p.fmFeedAmt   = get (Pid::fmFeed);
    p.wtPos       = get (Pid::wtPos);
    p.vecX        = get (Pid::vecX);
    p.vecY        = get (Pid::vecY);
    p.lfoRate     = get (Pid::lfoRate);
    p.lfoDepth    = get (Pid::lfoDepth);
    p.lfoTarget   = static_cast<int> (get (Pid::lfoTarget));
    p.lfoShape    = static_cast<int> (get (Pid::lfoShape));
    return p;
}

void EternityAudioProcessor::pushParamsToVoices()
{
    const VoiceParams p = readParamsFromAPVTS();
    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<UnifiedVoice*> (synth.getVoice (i)))
            v->setParams (p);
}

//==============================================================================
// processBlock
//==============================================================================
void EternityAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalOut   = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    if (numSamples == 0) return;

    for (int ch = 0; ch < totalOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    pushParamsToVoices();

    synth.renderNextBlock (buffer, midi, 0, numSamples);

    buffer.applyGain (m_apvts->getRawParameterValue (Pid::masterVol.getParamID())->load());

    // Digital degradation (mix-bus)
    const float degMix = m_apvts->getRawParameterValue (Pid::fxDegMix.getParamID())->load();
    if (degMix > 0.001f)
    {
        const float bits   = m_apvts->getRawParameterValue (Pid::fxBits.getParamID())->load();
        const int   dnSamp = static_cast<int> (
                             m_apvts->getRawParameterValue (Pid::fxDnSamp.getParamID())->load());
        const float levels = std::pow (2.0f, juce::jlimit (1.0f, 16.0f, bits));

        for (int ch = 0; ch < totalOut; ++ch)
        {
            float* const data = buffer.getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                const float dry = data[i];
                float wet = std::round (dry * levels) / levels;

                if (dnSamp > 1)
                {
                    if (++degDsCnt >= dnSamp) { degDsCnt = 0; degDsHeld = wet; }
                    wet = degDsHeld;
                }
                data[i] = dry + degMix * (wet - dry);
            }
        }
    }

    // Granular FX — lazy: zero CPU when toggled off
    const bool granOn =
        m_apvts->getRawParameterValue (Pid::fxGranOn.getParamID())->load() > 0.5f;
    if (granOn)
    {
        auto get = [this] (const juce::ParameterID& id) -> float
        {
            return m_apvts->getRawParameterValue (id.getParamID())->load();
        };
        granular.process (buffer,
                          get (Pid::fxGranDens),
                          get (Pid::fxGranSize),
                          get (Pid::fxGranPos),
                          get (Pid::fxGranSpray),
                          get (Pid::fxGranMix));
    }
}

//==============================================================================
// State persistence
//==============================================================================
void EternityAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = m_apvts->copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void EternityAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (m_apvts->state.getType()))
            m_apvts->replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
// Editor factory
//==============================================================================
juce::AudioProcessorEditor* EternityAudioProcessor::createEditor()
{
    return new EternityAudioProcessorEditor (*this);
}

//==============================================================================
// Plugin factory — required entry point
//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new EternityAudioProcessor();
}
