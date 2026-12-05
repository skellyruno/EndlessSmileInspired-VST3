#include "../Source/PluginProcessor.h"
#include <iostream>
#include <memory>

// Native offscreen editor capture. No substitute artwork and no host-emulation claim.
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc != 2)
        return 2;
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1]));
    if (out.createDirectory().failed())
        return 3;
    struct Scene { const char* file; float intensity; float preset; float corruption; int width; int height; };
    const Scene scenes[] {
        { "idle.png", 0.0f, 0.0f, 0.0f, 900, 510 },
        { "active.png", 75.0f, 4.0f, 0.35f, 900, 510 },
        { "compact.png", 110.0f, 7.0f, 0.70f, 680, 390 },
        { "large.png", 55.0f, 8.0f, 0.20f, 1200, 680 }
    };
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
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditorIfNeeded());
        if (! editor)
            return 4;
        editor->setSize (scene.width, scene.height);
        editor->setVisible (true);
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        if (! image.isValid() || image.getWidth() != scene.width || image.getHeight() != scene.height)
            return 5;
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
    }
    return 0;
}
