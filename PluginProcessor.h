#pragma once

//==============================================================================
// EternitySynth — PluginProcessor.h
// JSF++ compliant: all members initialised, no raw owning pointers,
// no static mutable state, explicit types throughout.
//==============================================================================

#include <JuceHeader.h>
#include <array>
#include <vector>
#include <random>
#include <atomic>
#include <cmath>

//==============================================================================
// Constants — in a namespace, not file-scope statics (JSF++ AV7)
//==============================================================================
namespace EternityConst
{
    constexpr int   MAX_VOICES      = 16;
    constexpr int   MAX_HARMONICS   = 64;
    constexpr int   WAVETABLE_SIZE  = 2048;
    constexpr int   NUM_WT_FRAMES   = 8;
    constexpr float TWO_PI          = 6.28318530718f;
    constexpr float HALF_PI         = 1.57079632679f;
}

//==============================================================================
// Parameter IDs — inline to avoid ODR violations across TUs (JSF++ AV7)
//==============================================================================
namespace Pid
{
    inline const juce::ParameterID engineType  { "engineType",  1 };
    inline const juce::ParameterID masterVol   { "masterVol",   1 };
    inline const juce::ParameterID glide       { "glide",       1 };
    inline const juce::ParameterID ampA        { "ampA",        1 };
    inline const juce::ParameterID ampD        { "ampD",        1 };
    inline const juce::ParameterID ampS        { "ampS",        1 };
    inline const juce::ParameterID ampR        { "ampR",        1 };
    inline const juce::ParameterID filterCutoff{ "filterCutoff",1 };
    inline const juce::ParameterID filterRes   { "filterRes",   1 };
    inline const juce::ParameterID filterEnv   { "filterEnv",   1 };
    inline const juce::ParameterID filterA     { "filterA",     1 };
    inline const juce::ParameterID filterD     { "filterD",     1 };
    inline const juce::ParameterID filterS     { "filterS",     1 };
    inline const juce::ParameterID filterR     { "filterR",     1 };
    inline const juce::ParameterID primWave    { "primWave",    1 };
    inline const juce::ParameterID primBits    { "primBits",    1 };
    inline const juce::ParameterID primDnSamp  { "primDnSamp",  1 };
    inline const juce::ParameterID addNumH     { "addNumH",     1 };
    inline const juce::ParameterID addTilt     { "addTilt",     1 };
    inline const juce::ParameterID addInharm   { "addInharm",   1 };
    inline const juce::ParameterID addEvenOdd  { "addEvenOdd",  1 };
    inline const juce::ParameterID fmAlgo      { "fmAlgo",      1 };
    inline const juce::ParameterID fmIdx1      { "fmIdx1",      1 };
    inline const juce::ParameterID fmIdx2      { "fmIdx2",      1 };
    inline const juce::ParameterID fmRat1      { "fmRat1",      1 };
    inline const juce::ParameterID fmRat2      { "fmRat2",      1 };
    inline const juce::ParameterID fmFeed      { "fmFeed",      1 };
    inline const juce::ParameterID wtPos       { "wtPos",       1 };
    inline const juce::ParameterID vecX        { "vecX",        1 };
    inline const juce::ParameterID vecY        { "vecY",        1 };
    inline const juce::ParameterID lfoRate     { "lfoRate",     1 };
    inline const juce::ParameterID lfoDepth    { "lfoDepth",    1 };
    inline const juce::ParameterID lfoTarget   { "lfoTarget",   1 };
    inline const juce::ParameterID lfoShape    { "lfoShape",    1 };
    inline const juce::ParameterID fxBits      { "fxBits",      1 };
    inline const juce::ParameterID fxDnSamp    { "fxDnSamp",    1 };
    inline const juce::ParameterID fxDegMix    { "fxDegMix",    1 };
    inline const juce::ParameterID fxGranOn    { "fxGranOn",    1 };
    inline const juce::ParameterID fxGranDens  { "fxGranDens",  1 };
    inline const juce::ParameterID fxGranSize  { "fxGranSize",  1 };
    inline const juce::ParameterID fxGranPos   { "fxGranPos",   1 };
    inline const juce::ParameterID fxGranSpray { "fxGranSpray", 1 };
    inline const juce::ParameterID fxGranMix   { "fxGranMix",   1 };
}

//==============================================================================
// SimpleADSR
//==============================================================================
struct SimpleADSR
{
    enum class State : int { Idle = 0, Attack, Decay, Sustain, Release };

    float  attack  = 0.01f;
    float  decay   = 0.30f;
    float  sustain = 0.70f;
    float  release = 0.50f;
    float  level   = 0.00f;
    State  state   = State::Idle;
    double sr      = 48000.0;

    void  noteOn()  noexcept { state = State::Attack; }
    void  noteOff() noexcept { if (state != State::Idle) state = State::Release; }
    bool  isActive() const noexcept { return state != State::Idle; }

    float next() noexcept
    {
        const float srF = static_cast<float> (sr);
        switch (state)
        {
            case State::Attack:
                level += 1.0f / (attack * srF);
                if (level >= 1.0f) { level = 1.0f; state = State::Decay; }
                break;
            case State::Decay:
                level -= (1.0f - sustain) / (decay * srF);
                if (level <= sustain) { level = sustain; state = State::Sustain; }
                break;
            case State::Sustain:
                level = sustain;
                break;
            case State::Release:
                level -= level / (release * srF);
                if (level < 0.0001f) { level = 0.0f; state = State::Idle; }
                break;
            default:
                level = 0.0f;
                break;
        }
        return level;
    }
};

//==============================================================================
// Wavetable builder — inline to avoid ODR
//==============================================================================
inline void buildWavetableFrame (int frameIndex, float* dst, int size) noexcept
{
    using namespace EternityConst;
    for (int i = 0; i < size; ++i)
    {
        const float phase = static_cast<float>(i) / static_cast<float>(size);
        const float t     = phase * TWO_PI;
        float s = 0.0f;

        switch (frameIndex)
        {
            case 0: s = std::sin(t); break;
            case 1:
                for (int k = 0; k < 16; ++k)
                {
                    const int n = 2 * k + 1;
                    const float sign = (k % 2 == 0) ? 1.0f : -1.0f;
                    s += sign * std::sin(static_cast<float>(n) * t)
                       / (static_cast<float>(n) * static_cast<float>(n));
                }
                s *= 8.0f / (TWO_PI * TWO_PI);
                break;
            case 2:
                for (int n = 1; n <= 24; ++n)
                    s += std::sin(static_cast<float>(n) * t) / static_cast<float>(n);
                s *= 2.0f / TWO_PI;
                break;
            case 3:
                for (int k = 0; k < 16; ++k)
                {
                    const int n = 2 * k + 1;
                    s += std::sin(static_cast<float>(n) * t) / static_cast<float>(n);
                }
                s *= 4.0f / TWO_PI;
                break;
            case 4:
                for (int n = 1; n <= 24; ++n)
                    s += (std::sin(static_cast<float>(n) * t)
                        - std::sin(static_cast<float>(n) * t * 0.5f))
                        / static_cast<float>(n);
                s *= 2.0f / TWO_PI;
                break;
            case 5:
            {
                float folded = std::sin(t);
                for (int pass = 0; pass < 3; ++pass)
                {
                    if (folded >  1.0f) folded =  2.0f - folded;
                    if (folded < -1.0f) folded = -2.0f - folded;
                }
                s = folded;
                break;
            }
            case 6:
                for (int n = 1; n <= 48; ++n)
                    s += std::sin(static_cast<float>(n) * t)
                       * std::pow(0.92f, static_cast<float>(n - 1))
                       / static_cast<float>(n);
                s *= 2.0f / TWO_PI;
                break;
            case 7:
                for (int k = 0; k < 8; ++k)
                {
                    const int n = 2 * k + 1;
                    s += std::sin(static_cast<float>(n) * t)
                       / std::sqrt(static_cast<float>(n));
                }
                s *= 0.5f;
                break;
            default: break;
        }
        dst[i] = juce::jlimit(-1.0f, 1.0f, s);
    }
}

//==============================================================================
// VoiceParams — plain data bundle, no heap, trivially copyable
//==============================================================================
struct VoiceParams
{
    int   engineType  = 0;
    float ampA = 0.01f, ampD = 0.30f, ampS = 0.70f, ampR = 0.50f;
    float filtCutoff = 8000.0f, filtRes = 0.10f, filtEnvAmt = 0.00f;
    float filtA = 0.01f, filtD = 0.30f, filtS = 0.50f, filtR = 0.50f;
    float glide      = 0.00f;
    int   primWave   = 2;
    float primBits   = 16.0f;
    int   primDnSamp = 1;
    int   addNumH    = 16;
    float addTilt    = 0.00f, addInharm = 0.00f, addEvenOdd = 0.50f;
    int   fmAlgo     = 0;
    float fmIdx1     = 2.00f, fmIdx2 = 1.00f;
    float fmRat1     = 2.00f, fmRat2 = 3.00f, fmFeedAmt = 0.00f;
    float wtPos      = 0.00f;
    float vecX       = 0.50f, vecY = 0.50f;
    float lfoRate    = 2.00f, lfoDepth = 0.00f;
    int   lfoTarget  = 0, lfoShape = 0;
};

//==============================================================================
// UnifiedVoice
//==============================================================================
class UnifiedVoice final : public juce::SynthesiserVoice
{
public:
    UnifiedVoice();

    void prepare (double sampleRate,
                  const float wavetable[EternityConst::NUM_WT_FRAMES]
                                       [EternityConst::WAVETABLE_SIZE]) noexcept;

    void setParams (const VoiceParams& p) noexcept { params = p; }

    bool canPlaySound (juce::SynthesiserSound*) override;
    void startNote    (int midiNoteNumber, float velocity,
                       juce::SynthesiserSound*, int currentPitchWheelPosition) override;
    void stopNote     (float velocity, bool allowTailOff) override;
    void pitchWheelMoved (int newValue) override;
    void controllerMoved (int controllerNumber, int newValue) override;
    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer,
                          int startSample, int numSamples) override;

private:
    double sr          = 48000.0;
    int    midiNote    = 60;
    float  velocity    = 1.0f;
    float  baseFreq    = 440.0f;
    float  currentFreq = 440.0f;

    SimpleADSR ampEg;
    SimpleADSR filtEg;

    juce::dsp::StateVariableTPTFilter<float> filter;

    std::array<double, EternityConst::MAX_HARMONICS> phases;

    float  fmFeedback = 0.0f;
    int    dsCounter  = 0;
    float  dsHeld     = 0.0f;
    double lfoPhase   = 0.0;
    float  lfoHeld    = 0.0f;

    float wt[EternityConst::NUM_WT_FRAMES][EternityConst::WAVETABLE_SIZE];

    VoiceParams params;

    std::mt19937 rng;
    std::uniform_real_distribution<float> distBipolar { -1.0f, 1.0f };

    float renderPrimitive() noexcept;
    float renderAdditive()  noexcept;
    float renderFM()        noexcept;
    float renderWavetable() noexcept;
    float renderVector()    noexcept;

    float readWT    (int frame, float phase01) const noexcept;
    float lfoTick() noexcept;
    float bitcrush  (float sample, float bits) const noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnifiedVoice)
};

//==============================================================================
// EternitySound
//==============================================================================
class EternitySound final : public juce::SynthesiserSound
{
public:
    bool appliesToNote    (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

//==============================================================================
// GranularFX
//==============================================================================
class GranularFX
{
public:
    struct Grain
    {
        float pos = 0.0f, inc = 1.0f;
        float envPhase = 0.0f, envInc = 0.0f;
        float panL = 0.707f, panR = 0.707f;
        bool  active = false;
    };
    static constexpr int MAX_GRAINS = 32;
    static constexpr int RING_SECONDS = 2;

    GranularFX() : sampleRate(48000.0), ringSize(0), writePos(0), untilNext(0.0f), rng(17u) {}

    void prepare(double sr, int maxBlock);
    void process(juce::AudioBuffer<float>& buf,
        float density, float size, float pos,
        float spray, float mix);
    void reset() noexcept;
private:
    double sampleRate = 48000.0;
    int    ringSize = 0;
    int    writePos = 0;
    float  untilNext = 0.0f;
    juce::AudioBuffer<float>      ring;
    std::array<Grain, MAX_GRAINS> pool;

    std::mt19937 rng{ 17u };
    std::uniform_real_distribution<float> dist{ -1.0f, 1.0f };

    void spawnGrain(float size, float pos, float spray) noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GranularFX)
};
//==============================================================================
// EternityAudioProcessor
//==============================================================================
class EternityAudioProcessor final : public juce::AudioProcessor
{
public:
    EternityAudioProcessor();
    ~EternityAudioProcessor() override = default;

    void prepareToPlay   (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock    (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void reset()          override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool   hasEditor()    const override { return true; }
    const  juce::String getName() const override { return JucePlugin_Name; }
    bool   acceptsMidi()  const override { return true; }
    bool   producesMidi() const override { return false; }
    bool   isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int  getNumPrograms()                      override { return 1; }
    int  getCurrentProgram()                   override { return 0; }
    void setCurrentProgram (int)               override {}
    const juce::String getProgramName (int)    override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& dest) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return *m_apvts; }

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState> m_apvts;

    juce::Synthesiser synth;

    float wavetable[EternityConst::NUM_WT_FRAMES][EternityConst::WAVETABLE_SIZE];

    GranularFX granular;

    float degDsHeld = 0.0f;
    int   degDsCnt  = 0;

    static juce::AudioProcessorValueTreeState::ParameterLayout buildLayout();
    VoiceParams readParamsFromAPVTS() const noexcept;
    void        pushParamsToVoices();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EternityAudioProcessor)
};
