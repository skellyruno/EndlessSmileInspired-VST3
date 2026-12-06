#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// Custom JUCE look-and-feel keeps the rotary dial consistent across Windows hosts.
class EndlessSmileInspiredLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu (juce::ComboBox&, juce::Label&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isMouseOverButton,
                         bool isButtonDown) override;

    // Position of the category tab along the cassette's preset timeline (0 = first
    // preset, 1 = last). Animated by the editor so the tab slides between presets.
    void setCassetteTabPosition (float newPosition) noexcept { cassetteTabPosition = newPosition; }
    void setSkinIndex (int index) noexcept { skinIndex = juce::jlimit (0, 3, index); }
    juce::Colour skin (juce::uint32 argb) const;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle,
                           juce::Slider&) override;

private:
    float cassetteTabPosition = 0.0f;
    int skinIndex = 0;

    // Everything on the dial that does not depend on the value is drawn once into
    // this image (at physical resolution) and reused, so dragging stays cheap.
    juce::Image dialCache;
    juce::Rectangle<int> dialCacheArea;
    int dialCacheWidth = 0;
    int dialCacheHeight = 0;
    float dialCacheScale = 0.0f;
    float dialCacheStart = 0.0f;
    float dialCacheEnd = 0.0f;

    // The knob cap, rescaled to physical pixels and rotated with the value.
    juce::Image knobCapImage;
};

class EndlessSmileInspiredAudioProcessorEditor : public juce::AudioProcessorEditor,
                                                 private juce::Timer
{
public:
    explicit EndlessSmileInspiredAudioProcessorEditor (EndlessSmileInspiredAudioProcessor&);
    ~EndlessSmileInspiredAudioProcessorEditor() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void rebuildBackgroundCache (float scale);
    void applySkin();
    void saveUiState();
    void setSettingsOpen (bool open);
    void layoutSettings (juce::Rectangle<int> requested);
    class SettingsPanel final : public juce::Component
    {
    public:
        explicit SettingsPanel (EndlessSmileInspiredAudioProcessorEditor& e) : editor (e) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
    private:
        EndlessSmileInspiredAudioProcessorEditor& editor;
        juce::Rectangle<int> startBounds;
        juce::Point<int> startPoint;
        int dragMode = 0;
    };
    void drawMascot (juce::Graphics&);
    void drawPanelChrome (juce::Graphics&) const;
    void drawFog (juce::Graphics&);
    juce::Colour skin (juce::uint32 argb) const { return lookAndFeel.skin (argb); }
    void drawBats (juce::Graphics&) const;
    juce::Rectangle<int> getBatBounds() const;
    void ensureFogImages();
    void buildFogTexture();
    juce::Rectangle<int> getFogBottomBand() const;
    juce::Rectangle<int> getFogTopBand() const;
    juce::Rectangle<int> getCharacterBounds() const;

    EndlessSmileInspiredAudioProcessor& owner;
    // Declare the LookAndFeel before the controls so it outlives them.
    EndlessSmileInspiredLookAndFeel lookAndFeel;
    juce::Slider intensity;
    juce::ComboBox preset;
    juce::TextButton previousPresetButton;
    juce::TextButton nextPresetButton;
    juce::Slider corruption;
    juce::TextButton syncButton, liteButton, skinButton, moonButton;
    SettingsPanel settingsPanel { *this };
    juce::Rectangle<int> settingsBounds;
    bool settingsOpen = false;
    bool settingsCustomized = false;
    juce::Image mascotCache;
    float mascotScale = 0.0f;
    bool mascotNeedsRender = true;
    double mascotRenderMs = 0.0;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> intensityAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> presetAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> corruptionAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAttachment;

    // UI state that is saved with the project (see saveUiState / the constructor).
    bool liteMode = false;
    int skinIndex = 0;
    int sceneIndex = 1;

    // Reactive and tempo-aware animation.
    float beatPhase = 0.0f;
    float levelSlow = 0.0f;
    float startle = 0.0f;

    // Tooltips need a TooltipWindow to appear; without one they are silently ignored.
    juce::TooltipWindow tooltipWindow { this, 700 };

    // UI-only animation state. The mascot follows the knob directly (no easing); only
    // blinking, sway and the preset tab are animated over time.
    // The static panel (gradient + grain) is rendered once per size, not every frame.
    juce::Image backgroundCache;
    float backgroundCacheScale = 0.0f;   // physical pixels per logical pixel the cache was built for
    float pixelScale = 1.0f;             // current scale, learnt in paint()

    // Fog bands pre-scaled to physical pixels so each frame is a plain 1:1 blit.
    juce::Image fogBottomImage, fogTopImage;
    float fogImageScale = 0.0f;
    int fogImageWidth = 0;

    // Self-tuning: if a repaint pass is slow, the decorative fog updates less often.
    double paintStartMs = 0.0;
    float paintPeakMs = 0.0f;
    bool skipCostSample = false;
    bool characterDirty = false;

    // Tileable fog texture, scrolled horizontally over the whole plugin.
    juce::Image fogTexture;
    static constexpr float fogOffsetA = 0.0f, fogOffsetB = 0.31f;
    bool intensityHover = false;
    bool corruptionHover = false;

    float tabSlide = 0.0f;
    float animationPhase = 0.0f;
    float animatedIntensity = 0.0f;
    float blinkAmount = 0.0f;
    int animationFrame = 0;
    int framesUntilBlink = 41;
    double lastTickMs = 0.0;             // for time-based animation steps

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EndlessSmileInspiredAudioProcessorEditor)
};
