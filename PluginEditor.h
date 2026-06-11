#pragma once

//==============================================================================
// EternitySynth — PluginEditor.h
// JSF++ compliant: all UI widgets owned by vectors, no leaked raw pointers.
//==============================================================================

#include <JuceHeader.h>
#include "PluginProcessor.h"

class EternityAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                           private juce::Timer
{
public:
    explicit EternityAudioProcessorEditor (EternityAudioProcessor& p);
    ~EternityAudioProcessorEditor() override;

    void paint   (juce::Graphics&) override;
    void resized() override;

private:
    //==========================================================================
    // Custom LookAndFeel — defined fully inline so no separate .cpp needed
    //==========================================================================
    struct RackLNF final : public juce::LookAndFeel_V4
    {
        void drawRotarySlider (juce::Graphics& g,
                               int x, int y, int width, int height,
                               float pos, float startAngle, float endAngle,
                               juce::Slider&) override
        {
            const float radius  = static_cast<float> (juce::jmin (width, height)) * 0.5f - 4.0f;
            const float centreX = static_cast<float> (x) + static_cast<float> (width)  * 0.5f;
            const float centreY = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
            const float angle   = startAngle + pos * (endAngle - startAngle);

            // Body
            g.setColour (juce::Colour::fromRGB (55, 55, 60));
            g.fillEllipse (centreX - radius, centreY - radius, radius * 2.0f, radius * 2.0f);

            // Arc
            juce::Path arc;
            arc.addArc (centreX - radius, centreY - radius,
                        radius * 2.0f, radius * 2.0f,
                        startAngle, angle, true);
            g.setColour (juce::Colour::fromRGB (100, 180, 255));
            g.strokePath (arc, juce::PathStrokeType (2.5f));

            // Pointer
            g.setColour (juce::Colours::white);
            const float px = centreX + std::sin (angle) * radius * 0.65f;
            const float py = centreY - std::cos (angle) * radius * 0.65f;
            g.drawLine (centreX, centreY, px, py, 2.0f);
        }
    };

    RackLNF lnf;

    //==========================================================================
    // Colours
    //==========================================================================
    static constexpr juce::uint8 BG_R  = 22;
    static constexpr juce::uint8 BG_G  = 22;
    static constexpr juce::uint8 BG_B  = 28;
    static constexpr juce::uint8 PNL_R = 38;
    static constexpr juce::uint8 PNL_G = 38;
    static constexpr juce::uint8 PNL_B = 44;

    //==========================================================================
    // Widget ownership — ALL widgets stored here; nothing leaks (JSF++ AV58)
    //==========================================================================
    std::vector<std::unique_ptr<juce::Slider>>    sliders;
    std::vector<std::unique_ptr<juce::ComboBox>>  combos;
    std::vector<std::unique_ptr<juce::ToggleButton>> toggles;
    std::vector<std::unique_ptr<juce::Label>>     labels;

    // JUCE parameter attachments — must outlive the widgets, so stored separately
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>>  sliderAttach;
    std::vector<std::unique_ptr<juce::ComboBoxParameterAttachment>> comboAttach;
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>>  buttonAttach;

    // Group panels (cosmetic only, no ownership of children)
    std::vector<std::unique_ptr<juce::GroupComponent>> groups;

    //==========================================================================
    // Section builders — each appends to the owned vectors above
    //==========================================================================
    // Returns raw pointer to the created slider (still owned by sliders vector)
    juce::Slider*  addKnob   (juce::Component* parent, const juce::ParameterID& pid,
                               const juce::String& label, int x, int y,
                               int w = 70, int h = 70);
    juce::Slider*  addHSlider(juce::Component* parent, const juce::ParameterID& pid,
                               int x, int y, int w, int h);
    juce::ComboBox* addCombo (juce::Component* parent, const juce::ParameterID& pid,
                               int x, int y, int w = 110, int h = 22);
    juce::ToggleButton* addToggle (juce::Component* parent, const juce::ParameterID& pid,
                                   const juce::String& text, int x, int y,
                                   int w = 70, int h = 22);

    void buildGlobalSection();
    void buildAmpSection();
    void buildFilterSection();
    void buildEngineSection();
    void buildLfoSection();
    void buildFxSection();

    void timerCallback() override {}   // Reserved for metering / animation

    EternityAudioProcessor&                    processor;
    juce::AudioProcessorValueTreeState&        apvts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EternityAudioProcessorEditor)
};
