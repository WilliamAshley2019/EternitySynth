#include "PluginEditor.h"

//==============================================================================
// Constructor
//==============================================================================
EternityAudioProcessorEditor::EternityAudioProcessorEditor (EternityAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processor (p),
      apvts     (p.getAPVTS())
{
    setLookAndFeel (&lnf);
    setSize (920, 620);
    setResizable (false, false);

    buildGlobalSection();
    buildAmpSection();
    buildFilterSection();
    buildEngineSection();
    buildLfoSection();
    buildFxSection();

    startTimerHz (20);
}

EternityAudioProcessorEditor::~EternityAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
// Widget factory helpers
// Each helper pushes a widget into the owning vector, attaches it to its
// parameter, adds it to the parent component, and returns the raw pointer.
// The raw pointer is NEVER owning — the vector owns it.
//==============================================================================
juce::Slider* EternityAudioProcessorEditor::addKnob (
    juce::Component* parent,
    const juce::ParameterID& pid,
    const juce::String& labelText,
    int x, int y, int w, int h)
{
    const juce::Colour bg    = juce::Colour::fromRGB (38, 38, 44);
    const juce::Colour acc   = juce::Colour::fromRGB (100, 180, 255);
    const juce::Colour white = juce::Colours::white;

    // --- Slider ---
    auto knob = std::make_unique<juce::Slider>();
    knob->setSliderStyle       (juce::Slider::RotaryHorizontalVerticalDrag);
    knob->setTextBoxStyle      (juce::Slider::TextBoxBelow, false, w, 14);
    knob->setColour            (juce::Slider::rotarySliderFillColourId,  acc);
    knob->setColour            (juce::Slider::textBoxTextColourId,       white);
    knob->setColour            (juce::Slider::textBoxBackgroundColourId, bg);
    knob->setColour            (juce::Slider::textBoxOutlineColourId,    juce::Colours::transparentBlack);
    knob->setBounds            (x, y + 14, w, h);
    knob->setLookAndFeel       (&lnf);

    juce::Slider* raw = knob.get();
    parent->addAndMakeVisible  (*raw);

    auto attach = std::make_unique<juce::SliderParameterAttachment> (
        *apvts.getParameter (pid.getParamID()), *raw, nullptr);

    sliders.push_back      (std::move (knob));
    sliderAttach.push_back (std::move (attach));

    // --- Label ---
    if (labelText.isNotEmpty())
    {
        auto lbl = std::make_unique<juce::Label>();
        lbl->setText      (labelText, juce::dontSendNotification);
        lbl->setFont      (juce::FontOptions { 10.0f });
        lbl->setColour    (juce::Label::textColourId, juce::Colours::lightgrey);
        lbl->setJustificationType (juce::Justification::centred);
        lbl->setBounds    (x, y, w, 14);
        parent->addAndMakeVisible (*lbl);
        labels.push_back  (std::move (lbl));
    }

    return raw;
}

juce::Slider* EternityAudioProcessorEditor::addHSlider (
    juce::Component* parent,
    const juce::ParameterID& pid,
    int x, int y, int w, int h)
{
    const juce::Colour acc   = juce::Colour::fromRGB (100, 180, 255);
    const juce::Colour bg    = juce::Colour::fromRGB (38, 38, 44);
    const juce::Colour white = juce::Colours::white;

    auto sl = std::make_unique<juce::Slider>();
    sl->setSliderStyle  (juce::Slider::LinearHorizontal);
    sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 16);
    sl->setColour       (juce::Slider::trackColourId,            acc);
    sl->setColour       (juce::Slider::thumbColourId,            acc);
    sl->setColour       (juce::Slider::textBoxTextColourId,      white);
    sl->setColour       (juce::Slider::textBoxBackgroundColourId, bg);
    sl->setColour       (juce::Slider::textBoxOutlineColourId,   juce::Colours::transparentBlack);
    sl->setBounds       (x, y, w, h);

    juce::Slider* raw = sl.get();
    parent->addAndMakeVisible (*raw);

    auto attach = std::make_unique<juce::SliderParameterAttachment> (
        *apvts.getParameter (pid.getParamID()), *raw, nullptr);

    sliders.push_back      (std::move (sl));
    sliderAttach.push_back (std::move (attach));
    return raw;
}

juce::ComboBox* EternityAudioProcessorEditor::addCombo (
    juce::Component* parent,
    const juce::ParameterID& pid,
    int x, int y, int w, int h)
{
    const juce::Colour bg  = juce::Colour::fromRGB (38, 38, 44);
    const juce::Colour acc = juce::Colour::fromRGB (100, 180, 255);

    auto cb = std::make_unique<juce::ComboBox>();
    cb->setColour (juce::ComboBox::backgroundColourId, bg);
    cb->setColour (juce::ComboBox::textColourId,       juce::Colours::white);
    cb->setColour (juce::ComboBox::outlineColourId,    acc);
    cb->setColour (juce::ComboBox::arrowColourId,      acc);
    cb->setBounds (x, y, w, h);

    juce::ComboBox* raw = cb.get();
    parent->addAndMakeVisible (*raw);

    auto attach = std::make_unique<juce::ComboBoxParameterAttachment> (
        *apvts.getParameter (pid.getParamID()), *raw, nullptr);

    combos.push_back      (std::move (cb));
    comboAttach.push_back (std::move (attach));
    return raw;
}

juce::ToggleButton* EternityAudioProcessorEditor::addToggle (
    juce::Component* parent,
    const juce::ParameterID& pid,
    const juce::String& text,
    int x, int y, int w, int h)
{
    auto btn = std::make_unique<juce::ToggleButton> (text);
    btn->setColour (juce::ToggleButton::textColourId,        juce::Colours::white);
    btn->setColour (juce::ToggleButton::tickColourId,        juce::Colour::fromRGB (100, 180, 255));
    btn->setColour (juce::ToggleButton::tickDisabledColourId, juce::Colours::grey);
    btn->setBounds (x, y, w, h);

    juce::ToggleButton* raw = btn.get();
    parent->addAndMakeVisible (*raw);

    auto attach = std::make_unique<juce::ButtonParameterAttachment> (
        *apvts.getParameter (pid.getParamID()), *raw, nullptr);

    toggles.push_back      (std::move (btn));
    buttonAttach.push_back (std::move (attach));
    return raw;
}

//==============================================================================
// addGroup helper — returns raw pointer, vector owns
//==============================================================================
static juce::GroupComponent* addGroupTo (
    std::vector<std::unique_ptr<juce::GroupComponent>>& vec,
    juce::Component* parent,
    const juce::String& title,
    juce::Rectangle<int> bounds)
{
    auto grp = std::make_unique<juce::GroupComponent> (title, title);
    grp->setColour (juce::GroupComponent::outlineColourId,
                    juce::Colour::fromRGB (70, 70, 80));
    grp->setColour (juce::GroupComponent::textColourId,
                    juce::Colour::fromRGB (160, 200, 255));
    grp->setBounds (bounds);

    juce::GroupComponent* raw = grp.get();
    parent->addAndMakeVisible (*raw);
    vec.push_back (std::move (grp));
    return raw;
}

//==============================================================================
// Section builders
//==============================================================================
void EternityAudioProcessorEditor::buildGlobalSection()
{
    // Row across the top: 0,0 → 920 x 60
    auto* grp = addGroupTo (groups, this, "Global", { 0, 0, 920, 60 });

    addCombo (grp, Pid::engineType,  8, 12, 130, 22);
    addKnob  (grp, Pid::masterVol,  "Vol",  160,  0, 60, 46);
    addKnob  (grp, Pid::glide,      "Glide",230,  0, 60, 46);
}

void EternityAudioProcessorEditor::buildAmpSection()
{
    // Left column, row 1 — 0,65 → 230 x 130
    auto* grp = addGroupTo (groups, this, "Amp Env", { 0, 65, 230, 130 });

    addKnob (grp, Pid::ampA, "A",   8, 14, 48, 48);
    addKnob (grp, Pid::ampD, "D",  62, 14, 48, 48);
    addKnob (grp, Pid::ampS, "S", 116, 14, 48, 48);
    addKnob (grp, Pid::ampR, "R", 170, 14, 48, 48);
}

void EternityAudioProcessorEditor::buildFilterSection()
{
    // Left column, row 2 — 0,200 → 230 x 210
    auto* grp = addGroupTo (groups, this, "Filter", { 0, 200, 230, 210 });

    addKnob (grp, Pid::filterCutoff, "Cut",  8,  14,  60, 56);
    addKnob (grp, Pid::filterRes,    "Res",  76, 14,  60, 56);
    addKnob (grp, Pid::filterEnv,    "Env", 144, 14,  60, 56);

    addKnob (grp, Pid::filterA, "A",   8,  88, 48, 48);
    addKnob (grp, Pid::filterD, "D",  62,  88, 48, 48);
    addKnob (grp, Pid::filterS, "S", 116,  88, 48, 48);
    addKnob (grp, Pid::filterR, "R", 170,  88, 48, 48);
}

void EternityAudioProcessorEditor::buildEngineSection()
{
    // Right side — 235,65 → 685 x 395
    auto* grp = addGroupTo (groups, this, "Synthesis Engine", { 235, 65, 685, 345 });

    // ---- Primitive ----
    auto* prim = addGroupTo (groups, grp, "Primitive", { 8, 18, 330, 60 });
    addCombo (prim, Pid::primWave,   4, 16, 100, 22);
    addKnob  (prim, Pid::primBits,   "Bits",  112, 0,  54, 46);
    // Integer slider for downsample
    addHSlider (prim, Pid::primDnSamp, 174, 22, 148, 22);

    // ---- Additive ----
    auto* add = addGroupTo (groups, grp, "Additive", { 8, 88, 330, 60 });
    addHSlider (add, Pid::addNumH,    4,  20, 70, 22);
    addKnob    (add, Pid::addTilt,    "Tilt",  84,  2, 48, 46);
    addKnob    (add, Pid::addInharm,  "Inhm", 138,  2, 48, 46);
    addKnob    (add, Pid::addEvenOdd, "E/O",  192,  2, 48, 46);

    // ---- FM ----
    auto* fm = addGroupTo (groups, grp, "FM", { 8, 158, 330, 64 });
    addCombo (fm, Pid::fmAlgo,   4, 18, 90, 22);
    addKnob  (fm, Pid::fmIdx1,  "I1",  102, 2, 42, 42);
    addKnob  (fm, Pid::fmIdx2,  "I2",  148, 2, 42, 42);
    addKnob  (fm, Pid::fmRat1,  "R1",  194, 2, 42, 42);
    addKnob  (fm, Pid::fmRat2,  "R2",  240, 2, 42, 42);
    addKnob  (fm, Pid::fmFeed,  "Fb",  286, 2, 42, 42);

    // ---- Wavetable ----
    auto* wt = addGroupTo (groups, grp, "Wavetable", { 348, 18, 328, 60 });
    addHSlider (wt, Pid::wtPos, 8, 22, 306, 22);

    // ---- Vector ----
    auto* vec = addGroupTo (groups, grp, "Vector", { 348, 88, 328, 60 });
    addKnob (vec, Pid::vecX, "X", 8,  2, 48, 46);
    addKnob (vec, Pid::vecY, "Y", 64, 2, 48, 46);
}

void EternityAudioProcessorEditor::buildLfoSection()
{
    // Bottom left — 0,415 → 230 x 100
    auto* grp = addGroupTo (groups, this, "LFO", { 0, 415, 460, 90 });

    addKnob  (grp, Pid::lfoRate,   "Rate",   8,  4, 56, 52);
    addKnob  (grp, Pid::lfoDepth,  "Depth", 70,  4, 56, 52);
    addCombo (grp, Pid::lfoTarget, 136, 18, 100, 22);
    addCombo (grp, Pid::lfoShape,  244, 18, 100, 22);
}

void EternityAudioProcessorEditor::buildFxSection()
{
    // Bottom right — 235,415 → 685 x 205
    auto* grp = addGroupTo (groups, this, "FX", { 0, 515, 920, 100 });

    // Degradation
    addKnob    (grp, Pid::fxBits,   "Bits",  8,  4,  52, 48);
    addHSlider (grp, Pid::fxDnSamp, 68,  24, 80, 22);
    addKnob    (grp, Pid::fxDegMix, "Mix", 158, 4,  52, 48);

    // Granular
    addToggle (grp, Pid::fxGranOn, "Granular", 225, 20, 80, 22);
    addKnob   (grp, Pid::fxGranDens,  "Dens",  315,  4, 52, 48);
    addKnob   (grp, Pid::fxGranSize,  "Size",  375,  4, 52, 48);
    addKnob   (grp, Pid::fxGranPos,   "Pos",   435,  4, 52, 48);
    addKnob   (grp, Pid::fxGranSpray, "Spray", 495,  4, 52, 48);
    addKnob   (grp, Pid::fxGranMix,   "Mix",   555,  4, 52, 48);
}

//==============================================================================
// paint / resized
//==============================================================================
void EternityAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour::fromRGB (BG_R, BG_G, BG_B));

    // Plugin title
    g.setColour (juce::Colour::fromRGB (100, 180, 255));
    g.setFont   (juce::FontOptions { 15.0f, juce::Font::bold });
    g.drawText  ("ETERNITY SYNTH", 480, 4, 240, 22,
                 juce::Justification::centredLeft, false);

    g.setColour (juce::Colour::fromRGB (60, 60, 70));
    g.drawHorizontalLine (62, 0.0f, static_cast<float> (getWidth()));
}

void EternityAudioProcessorEditor::resized()
{
    // All bounds are set in the build* methods via setBounds() calls.
    // Nothing to recalculate here unless we add resizing later.
}
