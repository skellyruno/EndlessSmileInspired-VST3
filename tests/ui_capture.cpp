#include "../Source/PluginProcessor.h"
#include <iostream>
#include <memory>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <cmath>

static void deleteEditor (juce::AudioProcessorEditor* editor)
{
    if (editor != nullptr)
    {
        editor->getAudioProcessor()->editorBeingDeleted (editor);
        delete editor;
    }
}

static int bench()
{
    constexpr int blockSize = 256;
    for (const int rate : { 48000, 96000, 192000 })
        for (int preset = 0; preset < 16; ++preset)
        {
            EndlessSmileInspiredAudioProcessor p;
            const auto set = [&] (const char* id, float v) { if (auto* q = p.state.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v)); };
            set ("preset", (float) preset); set ("intensity", 82.0f); set ("corruption", 0.25f); set ("mix", 0.8f);
            p.prepareToPlay (rate, blockSize);
            juce::AudioBuffer<float> audio (2, blockSize), input (2, blockSize);
            juce::MidiBuffer midi;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < blockSize; ++i)
                    input.setSample (c, i, 0.25f * std::sin (0.067f * (float) i + (float) c) + 0.08f * std::cos (0.23f * (float) i));
            uint64_t hash = 1469598103934665603ULL;
            double total = 0.0;
            for (int b = 0; b < 240; ++b)
            {
                if (b == 160) set ("intensity", 57.0f);
                if (b == 200) set ("corruption", 0.6f);
                for (int c = 0; c < 2; ++c) audio.copyFrom (c, 0, input, c, 0, blockSize);
                const auto begin = std::chrono::steady_clock::now();
                p.processBlock (audio, midi);
                const auto end = std::chrono::steady_clock::now();
                if (b >= 32) total += std::chrono::duration<double, std::micro> (end - begin).count();
                for (int c = 0; c < 2; ++c) for (int i = 0; i < blockSize; ++i)
                {
                    const float v = audio.getSample (c, i);
                    if (! std::isfinite (v)) return 9;
                    uint32_t bits; std::memcpy (&bits, &v, sizeof bits); hash = (hash ^ bits) * 1099511628211ULL;
                }
            }
            p.releaseResources();
            std::cout << rate << ',' << preset << ',' << total / 208.0 << ',' << hash << std::endl;
        }
    return 0;
}

// Native desktop peer test; runs on a private Xvfb display with Quick4 OS pointer input.
static int live (const juce::File& out)
{
    EndlessSmileInspiredAudioProcessor processor;
    if (auto* p = processor.state.getParameter ("intensity")) p->setValueNotifyingHost (p->convertTo0to1 (35.0f));
    std::unique_ptr<juce::AudioProcessorEditor, decltype (&deleteEditor)> editor (processor.createEditorIfNeeded(), &deleteEditor);
    if (! editor || out.createDirectory().failed()) return 20;
    editor->setSize (810, 459);
    editor->addToDesktop (0);
    editor->setTopLeftPosition (30, 30);
    editor->setVisible (true);
    editor->toFront (true);
    struct Monitor final : juce::Timer
    {
        EndlessSmileInspiredAudioProcessor& processor;
        juce::AudioProcessorEditor& editor;
        juce::File out;
        int ticks = 0;
        Monitor (EndlessSmileInspiredAudioProcessor& p, juce::AudioProcessorEditor& e, juce::File f)
            : processor (p), editor (e), out (f) { startTimer (100); }
        void timerCallback() override
        {
            auto* moon = dynamic_cast<juce::TextButton*> (editor.findChildWithID ("moon-settings"));
            auto* dial = editor.findChildWithID ("intensity");
            auto* corruption = editor.findChildWithID ("settings-corruption");
            const auto value = [&] (const char* id) { return (double) processor.state.getRawParameterValue (id)->load(); };
            juce::DynamicObject::Ptr data = new juce::DynamicObject();
            data->setProperty ("intensity", value ("intensity"));
            data->setProperty ("preset", value ("preset"));
            auto* selector = dynamic_cast<juce::ComboBox*> (editor.findChildWithID ("preset-selector"));
            data->setProperty ("presetPopup", selector != nullptr && selector->isPopupActive());
            data->setProperty ("corruption", value ("corruption"));
            data->setProperty ("sync", value ("sync"));
            data->setProperty ("lite", (bool) processor.state.state.getProperty ("lite", false));
            data->setProperty ("skin", (int) processor.state.state.getProperty ("skin", 0));
            data->setProperty ("settings", moon != nullptr && moon->getToggleState());
            data->setProperty ("corruptionVisible", corruption != nullptr && corruption->isVisible());
            data->setProperty ("hover", dial != nullptr && dial->isMouseOver (true));
            const auto bounds = [&] (juce::Component* c)
            {
                juce::Array<juce::var> box;
                if (c != nullptr) { const auto b = c->getScreenBounds(); box.add (b.getX()); box.add (b.getY()); box.add (b.getWidth()); box.add (b.getHeight()); }
                return juce::var (box);
            };
            data->setProperty ("editorBounds", bounds (&editor));
            data->setProperty ("dialBounds", bounds (dial));
            data->setProperty ("presetBounds", bounds (selector));
            data->setProperty ("previousBounds", bounds (editor.findChildWithID ("preset-previous")));
            data->setProperty ("nextBounds", bounds (editor.findChildWithID ("preset-next")));
            data->setProperty ("moonBounds", bounds (moon));
            data->setProperty ("panelBounds", bounds (editor.findChildWithID ("settings-panel")));
            data->setProperty ("syncBounds", bounds (editor.findChildWithID ("settings-sync")));
            data->setProperty ("liteBounds", bounds (editor.findChildWithID ("settings-lite")));
            data->setProperty ("skinBounds", bounds (editor.findChildWithID ("settings-skin")));
            data->setProperty ("corruptionBounds", bounds (corruption));
            out.getChildFile ("state.json").replaceWithText (juce::JSON::toString (juce::var (data.get())));
            if (++ticks > 180 || out.getChildFile ("stop").existsAsFile())
            {
                stopTimer();
                juce::MessageManager::getInstance()->stopDispatchLoop();
            }
        }
    } monitor (processor, *editor, out);
    juce::MessageManager::getInstance()->runDispatchLoop();
    editor->removeFromDesktop();
    return 0;
}

// Native offscreen editor capture. No substitute artwork and no host-emulation claim.
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc == 3 && juce::String::fromUTF8 (argv[1]) == "--live")
        return live (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[2])));
    if (argc == 2 && juce::String::fromUTF8 (argv[1]) == "--bench") return bench();
    const bool manifestProtocol = argc == 3 && juce::String::fromUTF8 (argv[1]) == "--output";
    if (argc != 2 && ! manifestProtocol) return 2;
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[manifestProtocol ? 2 : 1]));
    if (out.createDirectory().failed())
        return 3;
    struct Scene { const char* file; float intensity; float preset; float corruption; int width; int height; bool settings = false; bool lite = false; };
    const Scene scenes[] {
        { "idle.png", 0.0f, 0.0f, 0.0f, 810, 459 },
        { "active.png", 75.0f, 4.0f, 0.35f, 810, 459 },
        { "compact.png", 110.0f, 7.0f, 0.70f, 612, 351 },
        { "large.png", 55.0f, 8.0f, 0.20f, 1200, 680 },
        { "settings.png", 45.0f, 8.0f, 0.35f, 810, 459, true },
        { "settings-compact.png", 110.0f, 7.0f, 0.70f, 612, 351, true },
        { "lite.png", 75.0f, 4.0f, 0.35f, 810, 459, true, true }
    };
    juce::Array<juce::var> sceneManifest;
    for (const auto& scene : scenes)
    {
        EndlessSmileInspiredAudioProcessor processor;
        const auto set = [&] (const char* id, float value)
        {
            if (auto* p = processor.state.getParameter (id))
                p->setValueNotifyingHost (p->convertTo0to1 (value));
        };
        set ("intensity", scene.intensity);
        set ("preset", scene.preset);
        set ("corruption", scene.corruption);
        std::unique_ptr<juce::AudioProcessorEditor, decltype (&deleteEditor)> editor (processor.createEditorIfNeeded(), &deleteEditor);
        if (! editor)
            return 4;
        editor->setSize (scene.width, scene.height);
        editor->setVisible (true);
        auto* moon = dynamic_cast<juce::TextButton*> (editor->findChildWithID ("moon-settings"));
        auto* sync = dynamic_cast<juce::TextButton*> (editor->findChildWithID ("settings-sync"));
        auto* lite = dynamic_cast<juce::TextButton*> (editor->findChildWithID ("settings-lite"));
        auto* skin = dynamic_cast<juce::TextButton*> (editor->findChildWithID ("settings-skin"));
        auto* corruption = dynamic_cast<juce::Slider*> (editor->findChildWithID ("settings-corruption"));
        if (! moon || ! sync || ! lite || ! skin || ! corruption || corruption->isVisible() || sync->isVisible()) return 11;
        // Exercise the same callback as a click; actual pointer delivery is tested separately.
        moon->setToggleState (true, juce::dontSendNotification); moon->onClick();
        if (! sync->isVisible() || ! lite->isVisible() || ! skin->isVisible() || ! corruption->isVisible()) return 12;
        auto* panel = editor->findChildWithID ("settings-panel");
        if (! panel || panel->getWidth() > 160 || panel->getHeight() > 126) return 18;
        if (scene.width == 612 && (panel->getWidth() > 125 || panel->getHeight() > 102)) return 19;
        for (auto* control : { static_cast<juce::Component*> (sync), static_cast<juce::Component*> (lite),
                               static_cast<juce::Component*> (skin), static_cast<juce::Component*> (corruption) })
            if (! panel->getBounds().contains (control->getBounds())) return 20;
        if (sync->getBounds().intersects (lite->getBounds()) || sync->getBounds().intersects (skin->getBounds())
            || lite->getBounds().intersects (skin->getBounds()) || skin->getBounds().intersects (corruption->getBounds())) return 21;
        const bool syncBefore = sync->getToggleState();
        sync->setToggleState (! syncBefore, juce::sendNotificationSync);
        if ((processor.state.getRawParameterValue ("sync")->load() > 0.5f) == syncBefore) return 13;
        sync->setToggleState (syncBefore, juce::sendNotificationSync);
        corruption->setValue (0.555, juce::sendNotificationSync);
        if (std::abs (processor.state.getRawParameterValue ("corruption")->load() - 0.555f) > 0.0011f) return 14;
        corruption->setValue (scene.corruption, juce::sendNotificationSync);
        if (scene.lite) { lite->setToggleState (true, juce::dontSendNotification); lite->onClick(); }
        if (! scene.settings) { moon->setToggleState (false, juce::dontSendNotification); moon->onClick(); if (sync->isVisible()) return 15; }
        const auto warm = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        if (! warm.isValid()) return 16;
        double paintMs = 0.0;
        for (int i = 0; i < 30; ++i)
        {
            const auto begin = std::chrono::steady_clock::now();
            const auto frame = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            paintMs += std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - begin).count();
            if (! frame.isValid()) return 10;
        }
        std::cout << "paint-ms " << scene.file << " " << paintMs / 30.0 << std::endl;
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        if (! image.isValid() || image.getWidth() != scene.width || image.getHeight() != scene.height)
            return 5;
        // The default idle dial's heel crosses the bright metal ring here.
        // A leaked shadow opacity makes this interior patch gray instead of black.
        if (scene.intensity == 0.0f && scene.width == 810 && scene.height == 459)
        {
            float heel = 0.0f, reflection = 0.0f;
            for (int y = 83; y < 90; ++y)
                for (int x = 355; x < 363; ++x)
                    heel = juce::jmax (heel, image.getPixelAt (x, y).getFloatRed());
            for (int y = 124; y < 135; ++y)
                for (int x = 309; x < 322; ++x)
                    reflection = juce::jmax (reflection, image.getPixelAt (x, y).getFloatRed());
            if (heel > 0.14f || reflection < 0.65f)
            {
                std::cerr << "Dial opacity/reflection regression: " << heel << ", " << reflection << std::endl;
                return 22;
            }
            std::cout << "Dial opaque heel and specular reflection passed: " << heel << ", " << reflection << std::endl;
        }
        // Verify nonuniform real pixels; a blank canvas must not count as capture success.
        int differences = 0;
        const auto first = image.getPixelAt (0, 0);
        for (int y = 0; y < image.getHeight(); y += 8)
            for (int x = 0; x < image.getWidth(); x += 8)
                differences += image.getPixelAt (x, y) != first ? 1 : 0;
        if (differences < 100)
            return 6;
        juce::FileOutputStream stream (out.getChildFile (scene.file));
        juce::PNGImageFormat png;
        if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
            return 7;
        stream.flush();
        std::cout << scene.file << " " << image.getWidth() << "x" << image.getHeight() << std::endl;
        juce::DynamicObject::Ptr item = new juce::DynamicObject();
        item->setProperty ("file", scene.file);
        item->setProperty ("width", image.getWidth()); item->setProperty ("height", image.getHeight());
        sceneManifest.add (juce::var (item.get()));
    }
    juce::DynamicObject::Ptr manifest = new juce::DynamicObject();
    manifest->setProperty ("count", sceneManifest.size()); manifest->setProperty ("scenes", juce::var (sceneManifest));
    if (! out.getChildFile ("manifest.json").replaceWithText (juce::JSON::toString (juce::var (manifest.get())))) return 17;
    return 0;
}
