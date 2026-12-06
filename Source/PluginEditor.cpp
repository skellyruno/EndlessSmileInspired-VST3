#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>

namespace
{
    // Presets 1-7 are the original seven; 8-16 are the nine graveyard presets.
    constexpr int numPresets = 16;

    // ---- Skins: one function recolours every green accent (hue shift / desaturation). ----
    struct SkinDef { const char* name; float hueShift; float saturation; };
    const SkinDef skinDefs[4] { { "TOXIC", 0.0f, 1.0f }, { "BLOOD", 0.67f, 1.0f },
                                { "ICE", 0.25f, 1.0f },   { "INK", 0.0f, 0.0f } };
    // ---- Scenes: each preset category is a different page of the same storybook. ----
    struct SceneStyle
    {
        juce::uint32 skyTop, skyMid, skyBottom;
        juce::uint32 glow;   float glowAlpha;
        juce::uint32 moonLight, moonDark, moonHalo;
        juce::uint32 windowCore;   float windowAlpha;
        juce::uint32 mist;
        bool stars;
    };
    const SceneStyle sceneStyles[5] {
        // 0 SOFT: dusk
        { 0xff1a1230, 0xff3a1c3c, 0xff7a3a40,  0xffff8a3c, 0.30f,  0xfffff0d8, 0xffe0b89c, 0xffffd9a8,  0xffffc060, 0.90f,  0xffd8a090, true },
        // 1 MEDIUM: night
        { 0xff05070b, 0xff0d121a, 0xff1d2733,  0xff2fa6c8, 0.16f,  0xfff0f4f9, 0xffbcc7d6, 0xffdfe8f2,  0xfff0e08a, 0.90f,  0xff9fb0c0, true },
        // 2 HARD: blood-red night
        { 0xff0a0305, 0xff1a070a, 0xff3a0e12,  0xffd01c2a, 0.26f,  0xffe86a5a, 0xff8a1c20, 0xffff6050,  0xffff5040, 0.90f,  0xffb08088, true },
        // 3 EXTREME: everything is dead, the windows are dark
        { 0xff000000, 0xff150205, 0xff2a0508,  0xffff2a2a, 0.32f,  0xffa01c20, 0xff3a0508, 0xffff3030,  0xffff3030, 0.00f,  0xff905058, false },
        // 4 GRAVEYARD: toxic green mist (follows the skin)
        { 0xff05070b, 0xff0d121a, 0xff1d2733,  0xff1fbf6a, 0.22f,  0xfff0f4f9, 0xffbcc7d6, 0xffdfe8f2,  0xffd8ff7a, 0.90f,  0xff9fb0c0, true }
    };


    void strokeRoundedPath (juce::Graphics& g, const juce::Path& path,
                            juce::Colour colour, float thickness)
    {
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (thickness,
                        juce::PathStrokeType::curved,
                        juce::PathStrokeType::rounded));
    }

    // Deterministic lunar relief, evaluated only on a background cache rebuild.
    float lunarNoise (float x, float y) noexcept
    {
        const int ix = (int) std::floor (x), iy = (int) std::floor (y);
        const auto hash = [] (int a, int b)
        {
            auto n = (juce::uint32) a * 374761393u + (juce::uint32) b * 668265263u + 1274126177u;
            n = (n ^ (n >> 13u)) * 1274126177u;
            return (float) (n & 65535u) / 65535.0f;
        };
        float fx = x - (float) ix, fy = y - (float) iy;
        fx = fx*fx*(3.0f-2.0f*fx); fy = fy*fy*(3.0f-2.0f*fy);
        return juce::jmap (fy, juce::jmap (fx, hash (ix,iy), hash (ix+1,iy)),
                               juce::jmap (fx, hash (ix,iy+1), hash (ix+1,iy+1)));
    }
    void drawLunarSurface (juce::Graphics& g, float cx, float cy, float radius, float scale,
                           juce::Colour light, juce::Colour dark)
    {
        const int size = juce::jlimit (48, 384, juce::roundToInt (radius*scale*3.0f));
        juce::Image surface (juce::Image::ARGB, size, size, true);
        {
            juce::Image::BitmapData data (surface, juce::Image::BitmapData::writeOnly);
            struct Crater { float x,y,r; };
            constexpr Crater craters[] {{-.48f,-.31f,.23f},{.29f,-.42f,.18f},{.39f,.35f,.16f},
                {-.22f,.53f,.10f},{.09f,.18f,.08f},{-.63f,.12f,.09f},{.06f,-.69f,.07f},{.62f,-.05f,.10f}};
            const float half = (float) size * .5f;
            for (int py=0; py<size; ++py) for (int px=0; px<size; ++px)
            {
                const float u=((float)px+.5f-half)/half, v=((float)py+.5f-half)/half;
                const float rr=u*u+v*v;
                if (rr>=1.0f) continue;
                float tone=.49f+.43f*std::sqrt(1.0f-rr)-.10f*u-.10f*v;
                tone+=(lunarNoise(u*3.4f+11.0f,v*3.4f+9.0f)-.5f)*.43f;
                tone+=(lunarNoise(u*19.0f+20.0f,v*19.0f+31.0f)-.5f)*.24f;
                tone+=(lunarNoise(u*68.0f,v*68.0f)-.5f)*.09f;
                for (const auto& c:craters)
                {
                    const float dx=(u-c.x)/c.r, dy=(v-c.y)/c.r, d2=dx*dx+dy*dy;
                    if (d2<1.54f)
                        tone+=-.21f*juce::jmax(0.0f,1.0f-d2)+juce::jmax(0.0f,1.0f-std::abs(std::sqrt(d2)-.90f)*5.0f)*(.10f+.09f*(dx+dy));
                }
                data.setPixelColour(px,py,dark.interpolatedWith(light,juce::jlimit(0.0f,1.0f,tone))
                    .withAlpha(juce::jlimit(0.0f,1.0f,(1.0f-std::sqrt(rr))*half)));
            }
        }
        g.drawImage(surface,juce::Rectangle<float>(cx-radius,cy-radius,2.0f*radius,2.0f*radius));
    }

}

juce::Colour EndlessSmileInspiredLookAndFeel::skin (juce::uint32 argb) const
{
    const auto& def = skinDefs[skinIndex];
    const juce::Colour colour (argb);
    return skinIndex == 0 ? colour : colour.withRotatedHue (def.hueShift).withMultipliedSaturation (def.saturation);
}

void EndlessSmileInspiredLookAndFeel::drawRotarySlider (juce::Graphics& g,
    int x, int y, int width, int height, float sliderPosProportional,
    float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider)
{
    const float side = (float) juce::jmin (width, height);
    if (side <= 0.0f)
        return;
    const float cx = (float) x + (float) width * 0.5f;
    const float cy = (float) y + side * 0.57f;
    const float radius = side * 0.3725f;
    const float start = rotaryStartAngle, end = rotaryEndAngle;
    const float scale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    const juce::Rectangle<int> area (x, y, width, height);
    const int cacheW = juce::jmax (1, slider.getWidth()), cacheH = juce::jmax (1, slider.getHeight());
    if (! dialCache.isValid() || dialCacheArea != area || dialCacheWidth != cacheW
        || dialCacheHeight != cacheH || ! juce::approximatelyEqual (dialCacheScale, scale)
        || ! juce::approximatelyEqual (dialCacheStart, start) || ! juce::approximatelyEqual (dialCacheEnd, end))
    {
        dialCache = juce::Image (juce::Image::ARGB, juce::roundToInt ((float) cacheW * scale) + 1,
                                 juce::roundToInt ((float) cacheH * scale) + 1, true);
        juce::Graphics gg (dialCache);
        gg.addTransform (juce::AffineTransform::scale (scale));
        const auto disc = [&] (float r) { gg.fillEllipse (cx - r, cy - r, 2.0f * r, 2.0f * r); };
        gg.setColour (juce::Colour (0xff090a0b));
        gg.fillEllipse (cx - radius - 2.0f, cy - radius + 3.0f, radius * 2.0f + 4.0f, radius * 2.0f + 4.0f);
        // Neutral, satin metal hardware; all machining and shadows are cached.
        juce::ColourGradient metal (juce::Colour (0xfff8f9f5), cx, cy - radius,
                                    juce::Colour (0xff17191a), cx, cy + radius, false);
        metal.addColour (0.12, juce::Colour (0xfff0f1ee));
        metal.addColour (0.43, juce::Colour (0xffb5b7b4));
        metal.addColour (0.66, juce::Colour (0xff535553));
        metal.addColour (0.88, juce::Colour (0xff171a19));
        gg.setGradientFill (metal);
        disc (radius);
        juce::Random grain (428);
        const int lines = juce::jmax (64, juce::roundToInt (radius * scale * 1.7f));
        for (int line = -lines; line <= lines; ++line)
        {
            const float dy = radius * (float) line / (float) (lines + 1);
            const float dx = std::sqrt (juce::jmax (0.0f, radius * radius - dy * dy)) * 0.98f;
            gg.setColour ((line % 3 == 0 ? juce::Colours::white : juce::Colours::black)
                              .withAlpha (0.012f + 0.046f * grain.nextFloat()));
            const float from = cx - dx + grain.nextFloat() * dx * 0.20f;
            const float to = cx + dx - grain.nextFloat() * dx * 0.20f;
            gg.drawLine (from, cy + dy, to, cy + dy, 0.48f / scale);
        }
        // Random length machining scratches, cached at the physical resolution.
        for (int i = 0; i < 1300; ++i)
        {
            const float dy = (grain.nextFloat() * 2.0f - 1.0f) * radius;
            const float dx = std::sqrt (juce::jmax (0.0f, radius * radius - dy * dy)) * 0.98f;
            const float sx = cx + (grain.nextFloat() * 2.0f - 1.0f) * dx;
            const float ex = juce::jmin (cx + dx, sx + radius * (0.015f + 0.19f * grain.nextFloat()));
            gg.setColour ((i % 3 == 0 ? juce::Colours::white : juce::Colours::black)
                              .withAlpha (0.013f + 0.035f * grain.nextFloat()));
            gg.drawLine (sx, cy + dy, ex, cy + dy, 0.50f / scale);
        }
        gg.setColour (juce::Colour (0xffd1d3cf).withAlpha (0.42f));
        gg.drawEllipse (cx - radius, cy - radius, 2.0f * radius, 2.0f * radius, 1.0f);
        gg.setColour (juce::Colour (0xff202221));
        disc (radius * 0.785f);
        juce::ColourGradient hub (juce::Colour (0xff171918), cx - radius * 0.55f, cy - radius * 0.55f,
                                  juce::Colour (0xff070809), cx + radius * 0.60f, cy + radius * 0.60f, true);
        hub.addColour (0.54, juce::Colour (0xff101212));
        gg.setGradientFill (hub);
        disc (radius * 0.775f);
        juce::Path hubShine;
        hubShine.addCentredArc (cx, cy, radius * 0.768f, radius * 0.768f, 0.0f, -0.94f, -0.37f, true);
        strokeRoundedPath (gg, hubShine, juce::Colours::white.withAlpha (0.34f), radius * 0.012f);
        gg.setColour (juce::Colours::white.withAlpha (0.10f));
        gg.drawEllipse (cx - radius * 0.775f, cy - radius * 0.775f, radius * 1.550f, radius * 1.550f, 0.9f);
        juce::Path track;
        const float arcR = radius * 1.145f;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f, start, end, true);
        strokeRoundedPath (gg, track, juce::Colour (0xffa3a5a4), radius * 0.093f);
        // Mold the stop into the track rather than leaving an isolated dot.
        for (const auto angle : { start, end })
        {
            const float sx = std::sin (angle), sy = -std::cos (angle);
            const float ex = cx + sx * arcR, ey = cy + sy * arcR;
            const float mark = radius * 0.133f;
            const float mx = ex - sx * radius * 0.044f;
            const float my = ey - sy * radius * 0.044f;
            gg.setColour (juce::Colour (0xffa3a5a4));
            gg.fillEllipse (mx - mark, my - mark, mark * 2.0f, mark * 2.0f);
        }
        gg.setColour (juce::Colour (0xffe9e2cf));
        gg.setFont (juce::Font (juce::FontOptions (juce::jlimit (11.0f, 19.0f, side * 0.098f), juce::Font::bold)));
        gg.drawText ("INTENSITY", juce::roundToInt (cx - side * 0.5f),
                     juce::roundToInt (cy + radius * 1.22f + 8.0f),
                     juce::roundToInt (side), 20, juce::Justification::centred);
        dialCacheArea = area;
        dialCacheWidth = cacheW;
        dialCacheHeight = cacheH;
        dialCacheScale = scale;
        dialCacheStart = start;
        dialCacheEnd = end;
    }

    // One cached, asymmetric black lever, indexed at its pointed end.
    const int capPx = juce::jmax (2, juce::roundToInt (radius * 2.78f * scale));
    if (! knobCapImage.isValid() || knobCapImage.getWidth() != capPx)
    {
        knobCapImage = juce::Image (juce::Image::ARGB, capPx, capPx, true);
        juce::Graphics kg (knobCapImage);
        const float q = (float) capPx / 2.78f;
        kg.addTransform (juce::AffineTransform::scale (q).translated ((float) capPx*.5f,(float) capPx*.5f));
        // A single molded Bakelite body: continuous convex shoulders and a
        // broad squared heel, with a small inset ivory index at the nose.
        juce::Path lever;
        lever.startNewSubPath (0.025f, -1.285f);
        lever.cubicTo (0.115f, -1.28f, 0.259f, -0.98f, 0.355f, -0.62f);
        lever.cubicTo (0.448f, -0.26f, 0.465f, 0.14f, 0.439f, 0.55f);
        lever.cubicTo (0.425f, 0.84f, 0.365f, 1.12f, 0.325f, 1.255f);
        lever.quadraticTo (0.319f, 1.281f, 0.297f, 1.281f);
        lever.lineTo (-0.272f, 1.281f);
        lever.quadraticTo (-0.294f, 1.281f, -0.299f, 1.255f);
        lever.cubicTo (-0.348f, 1.03f, -0.397f, 0.71f, -0.419f, 0.34f);
        lever.cubicTo (-0.441f, -0.06f, -0.391f, -0.46f, -0.298f, -0.79f);
        lever.cubicTo (-0.218f, -1.06f, -0.095f, -1.266f, -0.025f, -1.285f);
        lever.quadraticTo (0.0f, -1.296f, 0.025f, -1.285f);
        lever.closeSubPath();
        kg.setColour (juce::Colours::black.withAlpha (0.44f));
        kg.fillPath (lever, juce::AffineTransform::translation (0.016f, 0.032f));

        // Shade the entire molded surface at once. A continuous curved
        // reflectance field replaces the old stacked, metallic-looking strokes.
        juce::Image mask (juce::Image::ARGB, capPx, capPx, true);
        {
            juce::Graphics mg (mask);
            mg.addTransform (juce::AffineTransform::scale (q).translated ((float) capPx * 0.5f, (float) capPx * 0.5f));
            mg.setColour (juce::Colours::white);
            mg.fillPath (lever);
        }
        juce::Image surface (juce::Image::ARGB, capPx, capPx, true);
        {
            juce::Image::BitmapData coverage (mask, juce::Image::BitmapData::readOnly);
            juce::Image::BitmapData pixels (surface, juce::Image::BitmapData::writeOnly);
            juce::Random texture (723);
            for (int py = 0; py < capPx; ++py)
                for (int px = 0; px < capPx; ++px)
                {
                    const float alpha = coverage.getPixelColour (px, py).getFloatAlpha();
                    if (alpha <= 0.0f)
                        continue;
                    const float u = ((float) px + 0.5f - (float) capPx * 0.5f) / q;
                    const float v = ((float) py + 0.5f - (float) capPx * 0.5f) / q;
                    const float transverse = u / 0.46f;
                    const float dome = std::sqrt (juce::jmax (0.0f, 1.0f - transverse * transverse));
                    const float reflectionCentre = -0.025f + 0.074f * u + 0.11f * u * u;
                    const float distance = (v - reflectionCentre);
                    const float falloff = std::exp (-0.85f * transverse * transverse);
                    const float spec = std::exp (-0.5f * (distance / 0.018f) * (distance / 0.018f));
                    const float shoulder = std::exp (-0.5f * (distance / 0.057f) * (distance / 0.057f));
                    const float grainValue = (texture.nextFloat() - 0.5f) * 0.012f;
                    const float diffuse = 0.013f + 0.028f * dome + 0.014f * juce::jlimit (0.0f, 1.0f, -v);
                    const float value = juce::jlimit (0.0f, 1.0f, diffuse + falloff * (0.99f * spec + 0.085f * shoulder) + grainValue);
                    pixels.setPixelColour (px, py, juce::Colour::fromFloatRGBA (value, value, value * 0.99f, alpha));
                }
        }
        // drawImage inherits the brush opacity: the shadow above uses 44%.
        // Restore full opacity so the lever's mask alone controls transparency.
        kg.setOpacity (1.0f);
        kg.drawImage (surface, juce::Rectangle<float> (-1.39f, -1.39f, 2.78f, 2.78f));
        kg.setColour (juce::Colours::white.withAlpha (0.095f));
        kg.strokePath (lever, juce::PathStrokeType (0.006f));
        juce::Path tip;
        tip.startNewSubPath (0.013f, -1.282f);
        tip.lineTo (-0.083f, -1.19f);
        tip.lineTo (0.087f, -1.198f);
        tip.closeSubPath();
        kg.setColour (juce::Colour (0xffe7e8e3));
        kg.fillPath (tip);
    }
    const float t = juce::jlimit (0.0f, 1.0f, sliderPosProportional);
    const float current = start + (end - start) * t;
    g.drawImageTransformed (dialCache, juce::AffineTransform::scale (1.0f / scale));
    const float halfPx = (float) knobCapImage.getWidth() * 0.5f;
    g.drawImageTransformed (knobCapImage, juce::AffineTransform::translation (-halfPx, -halfPx)
                            .rotated (current).scaled (1.0f / scale).translated (cx, cy));

    if (slider.isMouseOver (true) || slider.isMouseButtonDown())
    {
        const int bubbleY = juce::roundToInt ((float) y + 2.0f);
        const int bubbleX = juce::roundToInt (cx - 52.0f);
        g.setColour (juce::Colour (0xff111214));
        g.fillRoundedRectangle ((float) bubbleX, (float) bubbleY, 104.0f, 21.0f, 4.0f);
        g.setColour (juce::Colour (0xffa5a7a8));
        g.drawRoundedRectangle ((float) bubbleX, (float) bubbleY, 104.0f, 21.0f, 4.0f, 0.8f);
        g.setColour (juce::Colour (0xfff4f2eb));
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        g.drawText (juce::String ("INTENSITY  ") + juce::String (slider.getValue(), 1) + "%",
                    bubbleX, bubbleY, 104, 21, juce::Justification::centred);
    }
}

void EndlessSmileInspiredLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
    float sliderPos, float minSliderPos, float maxSliderPos, const juce::Slider::SliderStyle style,
    juce::Slider& slider)
{
    juce::ignoreUnused (minSliderPos, maxSliderPos, style);
    if (width <= 0 || height <= 0) return;
    const float compactScale = juce::jmin (1.0f, (float) height / 25.0f);
    g.saveState();
    g.addTransform (juce::AffineTransform::scale (compactScale));
    x = juce::roundToInt ((float) x / compactScale);
    y = juce::roundToInt ((float) y / compactScale);
    width = juce::roundToInt ((float) width / compactScale);
    height = juce::roundToInt ((float) height / compactScale);
    sliderPos /= compactScale;
    const float cy = (float) y + (float) height * 0.5f;
    const float left = (float) x + 7.0f;
    const float right = (float) x + (float) width - 7.0f;
    const juce::Colour accent = skin (0xff4dff2a);

    // Recessed track.
    g.setColour (juce::Colour (0xff050605).withAlpha (0.80f));
    g.fillRoundedRectangle (left, cy - 4.5f, right - left, 9.0f, 4.5f);
    g.setColour (accent.withAlpha (0.30f));
    g.drawRoundedRectangle (left, cy - 4.5f, right - left, 9.0f, 4.5f, 1.0f);

    // The infection spreading along the track.
    const float fillTo = juce::jlimit (left, right, sliderPos);
    if (fillTo > left + 1.5f)
    {
        g.setGradientFill (juce::ColourGradient (skin (0xff1c7a42), left, cy, accent, fillTo, cy, false));
        g.fillRoundedRectangle (left + 1.5f, cy - 3.0f, fillTo - left - 1.5f, 6.0f, 3.0f);
    }

    // Thumb: a tiny skull.
    g.setColour (accent.withAlpha (0.25f));
    g.fillEllipse (fillTo - 10.0f, cy - 10.0f, 20.0f, 20.0f);
    g.setColour (juce::Colour (0xffeee6d2));
    g.fillEllipse (fillTo - 6.0f, cy - 6.5f, 12.0f, 12.0f);
    g.setColour (juce::Colour (0xff1b181c));
    g.fillEllipse (fillTo - 3.8f, cy - 2.8f, 3.2f, 3.8f);
    g.fillEllipse (fillTo + 0.6f, cy - 2.8f, 3.2f, 3.8f);
    g.fillRect (fillTo - 0.6f, cy + 1.8f, 1.2f, 2.2f);
    if (slider.isMouseOver (true) || slider.isMouseButtonDown())
    {
        const int tx = juce::roundToInt (fillTo < (left + right) * 0.5f ? right - 62.0f : left);
        g.setColour (juce::Colour (0xff111214));
        g.fillRoundedRectangle ((float) tx, cy - 10.0f, 62.0f, 20.0f, 3.0f);
        g.setColour (juce::Colour (0xfff4f2eb));
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        g.drawText (juce::String (slider.getValue() * 100.0, 1) + "%", tx, juce::roundToInt (cy - 10.0f), 62, 20, juce::Justification::centred);
    }
    g.restoreState();
}

void EndlessSmileInspiredLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height,
    bool isButtonDown, int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox& box)
{
    juce::ignoreUnused (isButtonDown, buttonX, buttonY, buttonW, buttonH);
    juce::ignoreUnused (box);
    if (height <= 0 || width <= 0) return;
    const float layoutScale = juce::jlimit (0.65f, 1.32f, (float) height / 68.0f);
    g.saveState();
    g.addTransform (juce::AffineTransform::scale (layoutScale));
    width = juce::roundToInt ((float) width / layoutScale);
    height = juce::roundToInt ((float) height / layoutScale);
    // The category follows the sliding tab itself, so the label changes as the tab
    // passes each preset's notch rather than the instant a preset is chosen.
    const int tabIndex = juce::jlimit (0, numPresets - 1,
                                       juce::roundToInt (cassetteTabPosition * (float) (numPresets - 1)));
    const juce::String category = tabIndex <= 1 ? "SOFT"
        : (tabIndex <= 3 ? "MEDIUM" : (tabIndex <= 5 ? "HARD" : (tabIndex == 6 ? "EXTREME" : "GRAVEYARD")));
    const juce::Colour tabColour = tabIndex <= 1 ? juce::Colour (0xffffa13b)
        : (tabIndex <= 3 ? juce::Colour (0xff46b8d5)
        : (tabIndex <= 5 ? juce::Colour (0xffff5a4d)
        : (tabIndex == 6 ? juce::Colour (0xffb06cff) : skin (0xffbff7d0))));

    // Cast-metal housing and lower shadow.
    g.setColour (juce::Colours::black.withAlpha (0.34f));
    g.fillRoundedRectangle (3.0f, 4.0f, (float) width - 6.0f, (float) height - 5.0f, 5.0f);
    juce::ColourGradient casing (skin (0xff4b8064), 0.0f, 0.0f,
                                  skin (0xff102b20), (float) width, (float) height, false);
    casing.addColour (0.18, skin (0xff37684d));
    casing.addColour (0.72, skin (0xff214b35));
    g.setGradientFill (casing);
    g.fillRoundedRectangle (1.0f, 0.5f, (float) width - 4.0f, (float) height - 7.0f, 5.5f);
    g.setColour (skin (0xffc3dec9).withAlpha (0.52f));
    g.drawRoundedRectangle (1.5f, 1.0f, (float) width - 5.0f, (float) height - 8.0f, 5.0f, 1.0f);
    g.setColour (skin (0xff0a2117).withAlpha (0.92f));
    g.drawRoundedRectangle (4.0f, 3.5f, (float) width - 10.0f, (float) height - 13.0f, 3.0f, 1.0f);

    // Fine satin bevel and recessed label pocket, matching the hardware dial.
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawLine (8.0f, 4.5f, (float) width - 10.0f, 4.5f, 0.8f);
    g.setColour (juce::Colour (0xff060c09).withAlpha (0.85f));
    g.fillRoundedRectangle (7.0f, 20.0f, (float) width - 16.0f, (float) height - 27.0f, 4.0f);
    // Cream paper window, gently inset into the casing.
    juce::ColourGradient paper (juce::Colour (0xffeee9da), 8.0f, 21.0f,
                                 juce::Colour (0xffc2bbac), (float) width - 12.0f, (float) height, false);
    paper.addColour (0.30, juce::Colour (0xffe5e0d2));
    paper.addColour (0.82, juce::Colour (0xffded8c8));
    g.setGradientFill (paper);
    g.fillRoundedRectangle (9.0f, 22.0f, (float) width - 20.0f, (float) height - 31.0f, 3.0f);
    g.setColour (juce::Colour (0xffa49c8b).withAlpha (0.80f));
    g.drawRoundedRectangle (9.0f, 22.0f, (float) width - 20.0f, (float) height - 31.0f, 3.0f, 0.8f);

    // Recess shadow and a lower reflected edge (no repeated texture generation).
    g.setColour (juce::Colours::black.withAlpha (0.13f));
    g.drawLine (12.0f, 23.2f, (float) width - 14.0f, 23.2f, 1.1f);
    g.setColour (juce::Colours::white.withAlpha (0.34f));
    g.drawLine (12.0f, (float) height - 10.0f, (float) width - 14.0f, (float) height - 10.0f, 0.8f);
    // The category is a separate tab, like the original labelled preset cassette.
    // One fixed width for every category, so the tab never changes size as it slides.
    const float tabWidth = 80.0f;
    // The tab rides along a timeline with one notch per preset, so it slides
    // left to right as you step from the first preset to the last.
    const float tabMargin = 56.0f;
    const float travel = juce::jmax (1.0f, (float) width - 2.0f * tabMargin);
    const float tabCentre = tabMargin + cassetteTabPosition * travel;
    const float tabX = juce::jlimit (14.0f, (float) width - tabWidth - 14.0f, tabCentre - tabWidth * 0.5f);
    g.setColour (skin (0xff9cbd9f).withAlpha (0.18f));
    g.fillRect (tabMargin, 10.5f, travel, 1.0f);
    for (int notch = 0; notch < numPresets; ++notch)
    {
        const float nx = tabMargin + travel * (float) notch / (float) (numPresets - 1);
        g.setColour (skin (0xff081c12).withAlpha (0.80f));
        g.fillEllipse (nx - 1.6f, 9.4f, 3.2f, 3.2f);
    }

    g.setColour (skin (0xff0b3a1d).withAlpha (0.55f));
    g.fillRoundedRectangle (tabX + 1.5f, 4.5f, tabWidth + 2.0f, 16.5f, 1.5f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff383b38), tabX, 3.0f,
                                             juce::Colour (0xff171a18), tabX, 19.0f, false));
    g.fillRoundedRectangle (tabX, 3.0f, tabWidth, 16.0f, 2.0f);
    g.setColour (tabColour);
    g.fillRect (tabX + 3.0f, 16.0f, tabWidth - 6.0f, 2.0f);
    g.setColour (juce::Colour (0xfff1ece6));
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.drawText (category, juce::Rectangle<int> ((int) tabX + 2, 3, (int) tabWidth - 4, 13),
                juce::Justification::centred);

    // Rivets and an understated down-chevron remain clear at small sizes.
    for (const float sx : { 7.0f, (float) width - 9.0f })
    {
        g.setColour (skin (0xff0f4a28));
        g.fillEllipse (sx - 1.7f, (float) height * 0.53f - 1.7f, 3.4f, 3.4f);
        g.setColour (skin (0xffd9ffe6));
        g.fillEllipse (sx - 0.7f, (float) height * 0.53f - 1.1f, 1.3f, 1.3f);
    }
    const float arrowCX = (float) width - 25.0f;
    const float arrowCY = (float) height * 0.66f;
    juce::Path arrow;
    arrow.startNewSubPath (arrowCX - 6.0f, arrowCY - 2.0f);
    arrow.lineTo (arrowCX, arrowCY + 3.5f);
    arrow.lineTo (arrowCX + 6.0f, arrowCY - 2.0f);
    strokeRoundedPath (g, arrow, juce::Colour (0xff342630), 2.4f);
    g.restoreState();
}

void EndlessSmileInspiredLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    const float compactScale = juce::jlimit (0.65f, 1.32f, (float) box.getHeight() / 68.0f);
    label.setBounds (juce::roundToInt (18.0f * compactScale), juce::roundToInt (25.0f * compactScale),
                     juce::jmax (1, box.getWidth() - juce::roundToInt (58.0f * compactScale)),
                     juce::jmax (1, box.getHeight() - juce::roundToInt (34.0f * compactScale)));
    label.setJustificationType (juce::Justification::centredLeft);
    label.setFont (juce::Font (juce::FontOptions (juce::jmax (1.0f, 14.5f * compactScale), juce::Font::bold)));
}

juce::PopupMenu::Options EndlessSmileInspiredLookAndFeel::getOptionsForComboBoxPopupMenu (juce::ComboBox& box, juce::Label& label)
{
    // The cassette's label grows with the editor. The popup should stay readable
    // without adopting the label's oversized height or scrolling unnecessarily.
    const int rowHeight = juce::jlimit (20, 26, juce::roundToInt ((float) box.getHeight() * 0.35f));
    return juce::LookAndFeel_V4::getOptionsForComboBoxPopupMenu (box, label)
        .withStandardItemHeight (rowHeight)
        .withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::upwards);
}

void EndlessSmileInspiredLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
    const juce::Colour& backgroundColour, bool highlighted, bool down)
{
    juce::ignoreUnused (backgroundColour);
    if (button.getName() == "moon-settings")
    {
        // Natural moon artwork lives in the cached background; no settings glyph.
        if (highlighted || down)
        {
            g.setColour (juce::Colours::white.withAlpha (down ? 0.32f : 0.18f));
            g.drawEllipse (button.getLocalBounds().toFloat().reduced (0.8f), 1.1f);
        }
        return;
    }
    if (button.getName() == "pill")
    {
        const auto pill = button.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = button.getToggleState();
        const juce::Colour accent = skin (0xff4dff2a);
        g.setColour (juce::Colour (0xff0b100c).withAlpha (0.84f));
        g.fillRoundedRectangle (pill.getX(), pill.getY(), pill.getWidth(), pill.getHeight(), pill.getHeight() * 0.5f);
        if (on)
        {
            g.setColour (accent.withAlpha (0.20f));
            g.fillRoundedRectangle (pill.getX(), pill.getY(), pill.getWidth(), pill.getHeight(), pill.getHeight() * 0.5f);
        }
        g.setColour (accent.withAlpha (on ? 0.95f : (highlighted ? 0.75f : 0.45f)));
        g.drawRoundedRectangle (pill.getX(), pill.getY(), pill.getWidth(), pill.getHeight(),
                                pill.getHeight() * 0.5f, down ? 2.0f : 1.2f);
        return;
    }
    const auto b = button.getLocalBounds().toFloat();
    const bool previous = button.getName() == "preset-previous";
    const float midY = b.getCentreY();
    const float inset = b.getWidth() * 0.13f;
    juce::Path arrow;
    if (previous)
    {
        arrow.startNewSubPath (inset, midY);
        arrow.lineTo (b.getWidth() * 0.44f, midY - b.getHeight() * 0.43f);
        arrow.lineTo (b.getWidth() * 0.44f, midY - b.getHeight() * 0.20f);
        arrow.lineTo (b.getWidth() - inset, midY - b.getHeight() * 0.20f);
        arrow.lineTo (b.getWidth() - inset, midY + b.getHeight() * 0.20f);
        arrow.lineTo (b.getWidth() * 0.44f, midY + b.getHeight() * 0.20f);
        arrow.lineTo (b.getWidth() * 0.44f, midY + b.getHeight() * 0.43f);
    }
    else
    {
        arrow.startNewSubPath (b.getWidth() - inset, midY);
        arrow.lineTo (b.getWidth() * 0.56f, midY - b.getHeight() * 0.43f);
        arrow.lineTo (b.getWidth() * 0.56f, midY - b.getHeight() * 0.20f);
        arrow.lineTo (inset, midY - b.getHeight() * 0.20f);
        arrow.lineTo (inset, midY + b.getHeight() * 0.20f);
        arrow.lineTo (b.getWidth() * 0.56f, midY + b.getHeight() * 0.20f);
        arrow.lineTo (b.getWidth() * 0.56f, midY + b.getHeight() * 0.43f);
    }
    arrow.closeSubPath();
    g.setColour (juce::Colours::black.withAlpha (0.32f));
    g.fillPath (arrow, juce::AffineTransform::translation (1.0f, 2.0f));
    const juce::Colour arrowTop = down ? juce::Colour (0xff97734b)
                                       : (highlighted ? juce::Colour (0xffecd4a1) : juce::Colour (0xffc9ac76));
    const juce::Colour arrowBottom = down ? juce::Colour (0xff61401f)
                                          : (highlighted ? juce::Colour (0xffaf7940) : juce::Colour (0xff78502e));
    juce::ColourGradient bronze (arrowTop, 0.0f, b.getY(), arrowBottom, 0.0f, b.getBottom(), false);
    bronze.addColour (0.38, arrowTop.interpolatedWith (arrowBottom, 0.18f));
    bronze.addColour (0.70, arrowTop.interpolatedWith (arrowBottom, 0.76f));
    g.setGradientFill (bronze);
    g.fillPath (arrow);
    g.saveState();
    g.reduceClipRegion (arrow, juce::AffineTransform());
    g.setColour (juce::Colour (0xfff2dfb3).withAlpha (0.55f));
    g.strokePath (arrow, juce::PathStrokeType (1.7f), juce::AffineTransform::translation (0.0f, 0.9f));
    g.setColour (juce::Colour (0xff2f2017).withAlpha (0.55f));
    g.strokePath (arrow, juce::PathStrokeType (1.5f), juce::AffineTransform::translation (0.0f, -0.8f));
    g.restoreState();
    g.setColour (juce::Colour (0xff59412c));
    g.strokePath (arrow, juce::PathStrokeType (0.9f, juce::PathStrokeType::mitered));
}

void EndlessSmileInspiredLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button,
    bool isMouseOverButton, bool isButtonDown)
{
    juce::ignoreUnused (isMouseOverButton, isButtonDown);
    if (button.getName() == "moon-settings") return;
    if (button.getName() == "pill")
    {
        g.setColour (button.getToggleState() ? skin (0xff4dff2a) : juce::Colour (0xffd9d4c4).withAlpha (0.85f));
        g.setFont (juce::Font (juce::FontOptions (juce::jlimit (8.0f, 10.0f, (float) button.getHeight() * 0.48f), juce::Font::bold)));
        g.drawText (button.getButtonText(), button.getLocalBounds(), juce::Justification::centred);
        return;
    }
    // The preset arrows intentionally use custom silhouettes instead of text glyphs.
}

EndlessSmileInspiredAudioProcessorEditor::EndlessSmileInspiredAudioProcessorEditor
    (EndlessSmileInspiredAudioProcessor& p)
    : AudioProcessorEditor (&p), owner (p)
{
    setOpaque (true);
    setSize (810, 459);
    setResizable (true, true);
    setResizeLimits (612, 351, 1400, 790);
    setLookAndFeel (&lookAndFeel);
    lookAndFeel.setColour (juce::PopupMenu::backgroundColourId, skin (0xff0e1913));
    lookAndFeel.setColour (juce::PopupMenu::textColourId, juce::Colour (0xffe9e2cf));
    lookAndFeel.setColour (juce::PopupMenu::highlightedBackgroundColourId, skin (0xff365e48));
    lookAndFeel.setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xfff5f0e5));
    lookAndFeel.setColour (juce::PopupMenu::headerTextColourId, skin (0xffbff7d0));

    intensity.setName ("intensity");
    intensity.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    intensity.setBufferedToImage (true);
    intensity.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    intensity.setRange (0.0, 110.0, 0.1);
    intensity.setNumDecimalPlacesToDisplay (2);
    intensity.setMouseDragSensitivity (170);               // shorter drag for the full range
    intensity.setDoubleClickReturnValue (true, 0.0);        // double-click resets to zero
    intensity.setRotaryParameters (juce::MathConstants<float>::pi * 1.28f,
                                  juce::MathConstants<float>::pi * 2.72f, true);
    intensity.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    intensity.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (intensity);

    // ASCII separators avoid mojibake in MSVC builds with inconsistent source encodings.
    const juce::StringArray presetNames {
        "FIST IN THE AIR",
        "HELIUM JUMPING",
        "NO LIMIT",
        "FACE MELTING JOY",
        "SMACK YOU IN THE FACE",
        "BROKEN TEETH",
        "DADA DYNAMITE",
        "MIDNIGHT HOWL",
        "BANSHEE SCREAM",
        "GHOST WHISPER",
        "RATTLING BONES",
        "CRYPT DRONE",
        "WAILING WRAITH",
        "ZOMBIE GROAN",
        "COFFIN CREAK",
        "HAUNTED BELLS"
    };
    // Group the dropdown by category. Headings are not items, so ids still run 1..16
    // and the parameter attachment is unaffected.
    for (int i = 0; i < presetNames.size(); ++i)
    {
        if (i == 0) preset.addSectionHeading ("SOFT");
        if (i == 2) preset.addSectionHeading ("MEDIUM");
        if (i == 4) preset.addSectionHeading ("HARD");
        if (i == 6) preset.addSectionHeading ("EXTREME");
        if (i == 7) preset.addSectionHeading ("GRAVEYARD");
        preset.addItem (presetNames[i], i + 1);
    }
    preset.setJustificationType (juce::Justification::centredLeft);
    preset.setColour (juce::ComboBox::textColourId, juce::Colour (0xff30252b));
    preset.setColour (juce::ComboBox::arrowColourId, juce::Colour (0xff30252b));
    preset.setTooltip ("Choose a build-up profile. Previous/next arrows also cycle the presets.");
    preset.setWantsKeyboardFocus (true);
    preset.onChange = [this]
    {
        // Each preset has a one-line story; each category is a different scene.
        static const char* const stories[numPresets] {
            "Something below the soil reaches for the sky.",
            "The dead are lighter than they look.",
            "Nothing here is buried deep enough.",
            "It smiles. It keeps smiling. It cannot stop.",
            "A cold hand finds your cheek in the dark.",
            "Every bite is the last thing it remembers.",
            "Light the fuse. The graveyard is listening.",
            "The wind has learned your name.",
            "Someone close is about to die.",
            "Something is saying it right behind your ear.",
            "Under the stones, the dry things stir.",
            "The crypt hums the song it was buried with.",
            "She sings for those who never came home.",
            "It remembers hunger, and nothing else.",
            "The lid was nailed from the outside. Or was it?",
            "Nobody is ringing them."
        };
        const int id = juce::jlimit (1, numPresets, juce::jmax (1, preset.getSelectedId()));
        preset.setTooltip (stories[id - 1]);

        const int newScene = id <= 2 ? 0 : (id <= 4 ? 1 : (id <= 6 ? 2 : (id == 7 ? 3 : 4)));
        if (newScene != sceneIndex)
        {
            sceneIndex = newScene;
            backgroundCache = juce::Image();   // rebuilt on the next paint
            repaint();
        }
    };
    preset.setComponentID ("preset-selector");
    preset.setBufferedToImage (true);
    addAndMakeVisible (preset);

    previousPresetButton.setName ("preset-previous");
    previousPresetButton.setComponentID ("preset-previous");
    previousPresetButton.setButtonText ("");
    previousPresetButton.setTooltip ("Previous preset");
    previousPresetButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    previousPresetButton.onClick = [this]
    {
        const int id = preset.getSelectedId();
        preset.setSelectedId (id <= 1 ? numPresets : id - 1, juce::sendNotificationSync);
    };
    addAndMakeVisible (previousPresetButton);

    nextPresetButton.setName ("preset-next");
    nextPresetButton.setComponentID ("preset-next");
    nextPresetButton.setButtonText ("");
    nextPresetButton.setTooltip ("Next preset");
    nextPresetButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    nextPresetButton.onClick = [this]
    {
        const int id = preset.getSelectedId();
        preset.setSelectedId (id >= numPresets ? 1 : id + 1, juce::sendNotificationSync);
    };
    addAndMakeVisible (nextPresetButton);

    intensity.setTooltip (""); // The immediate in-control value replaces the delayed story tooltip.
    previousPresetButton.setTooltip ("Turn the page back.");
    nextPresetButton.setTooltip ("Turn the page.");

    corruption.setName ("corruption");
    corruption.setSliderStyle (juce::Slider::LinearHorizontal);
    corruption.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    corruption.setRange (0.0, 1.0, 0.001);
    corruption.setDoubleClickReturnValue (true, 0.0);
    corruption.setTooltip (""); // Immediate value readout; no competing delayed popup.
    corruption.onValueChange = [this] { characterDirty = true; };
    addAndMakeVisible (corruption);

    for (auto* pill : { &syncButton, &liteButton, &skinButton })
    {
        pill->setName ("pill");
        pill->setMouseCursor (juce::MouseCursor::PointingHandCursor);
        addAndMakeVisible (*pill);
    }
    moonButton.setName ("moon-settings");
    moonButton.setTooltip ("Click moon for settings");
    moonButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    moonButton.setClickingTogglesState (true);
    moonButton.onClick = [this] { setSettingsOpen (moonButton.getToggleState()); };
    addAndMakeVisible (moonButton);
    settingsPanel.setComponentID ("settings-panel");
    addChildComponent (settingsPanel);
    setSettingsOpen (false);
    syncButton.setComponentID ("settings-sync");
    liteButton.setComponentID ("settings-lite");
    skinButton.setComponentID ("settings-skin");
    moonButton.setComponentID ("moon-settings");
    corruption.setComponentID ("settings-corruption");
    intensity.setComponentID ("intensity");
    syncButton.setButtonText ("SYNC");
    syncButton.setClickingTogglesState (true);
    syncButton.setTooltip ("Keep time: the delay, the riser and the bats follow the host tempo.");
    liteButton.setButtonText ("LITE");
    liteButton.setClickingTogglesState (true);
    liteButton.setTooltip ("Fewer ghosts, less fog, a calmer machine.");
    skinButton.setTooltip ("Change the colour of the curse.");

    liteMode = (bool) p.state.state.getProperty ("lite", false);
    skinIndex = juce::jlimit (0, 3, (int) p.state.state.getProperty ("skin", 0));
    liteButton.setToggleState (liteMode, juce::dontSendNotification);
    liteButton.onClick = [this]
    {
        liteMode = liteButton.getToggleState();
        mascotNeedsRender = true;
        saveUiState();
        backgroundCache = juce::Image();
        repaint();
    };
    skinButton.onClick = [this]
    {
        skinIndex = (skinIndex + 1) % 4;
        saveUiState();
        applySkin();
    };

    intensityAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
        (p.state, "intensity", intensity);
    corruptionAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
        (p.state, "corruption", corruption);
    syncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
        (p.state, "sync", syncButton);
    presetAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
        (p.state, "preset", preset);

    // Begin from the restored parameter state instead of animating from zero
    // whenever the editor is reopened.
    animatedIntensity = juce::jlimit (0.0f, 1.0f, (float) intensity.getValue() / 110.0f);
    preset.onChange();
    applySkin();
    tabSlide = (float) (juce::jmax (1, preset.getSelectedId()) - 1) / (float) (numPresets - 1);
    lookAndFeel.setCassetteTabPosition (tabSlide);
    if (! liteMode)
        buildFogTexture();

    // The mascot follows the knob with time-based easing, independently of the control.
    intensity.onValueChange = [this]
    {
        // State is set at once; the bounded animation timer paints it. Painting here on every
        // mouse-move event could mean well over 100 big repaints a second while dragging.
        characterDirty = true;
    };
    startTimerHz (30);
}

EndlessSmileInspiredAudioProcessorEditor::~EndlessSmileInspiredAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void EndlessSmileInspiredAudioProcessorEditor::paint (juce::Graphics& g)
{
    // The static panel comes from a cache stored at physical-pixel resolution, so every
    // repaint is a plain 1:1 copy instead of a scaled one.
    paintStartMs = juce::Time::getMillisecondCounterHiRes();
    pixelScale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! backgroundCache.isValid() || ! juce::approximatelyEqual (backgroundCacheScale, pixelScale))
    {
        if (! liteMode)
        {
            if (! fogTexture.isValid()) buildFogTexture();
            ensureFogImages();
        }
        rebuildBackgroundCache (pixelScale);
        skipCostSample = true;
    }
    g.setOpacity (1.0f);
    if (backgroundCache.isValid())
    {
        if (juce::approximatelyEqual (pixelScale, 1.0f))
            g.drawImageAt (backgroundCache, 0, 0);
        else
            g.drawImageTransformed (backgroundCache, juce::AffineTransform::scale (1.0f / pixelScale));
    }
    if (g.clipRegionIntersects (getBatBounds()))
        drawBats (g);

    // Paint the expensive mascot only when its animation pose changes, not for knob,
    // settings, fog or host repaint events. Its transparent cache has bounded area.
    const auto region = getCharacterBounds();
    if (g.clipRegionIntersects (region))
    {
        if (! mascotCache.isValid() || ! juce::approximatelyEqual (mascotScale, pixelScale) || mascotNeedsRender)
        {
            const auto began = juce::Time::getMillisecondCounterHiRes();
            const int pw = juce::jmax (1, juce::roundToInt ((float) region.getWidth() * pixelScale));
            const int ph = juce::jmax (1, juce::roundToInt ((float) region.getHeight() * pixelScale));
            if (! mascotCache.isValid() || mascotCache.getWidth() != pw || mascotCache.getHeight() != ph)
                mascotCache = juce::Image (juce::Image::ARGB, pw, ph, true);
            else
                mascotCache.clear (mascotCache.getBounds(), juce::Colours::transparentBlack);
            juce::Graphics mg (mascotCache);
            mg.addTransform (juce::AffineTransform::translation ((float) -region.getX(), (float) -region.getY()).scaled (pixelScale));
            drawMascot (mg);
            mascotRenderMs = juce::Time::getMillisecondCounterHiRes() - began;
            mascotScale = pixelScale;
            mascotNeedsRender = false;
        }
        // Graphics retains brush alpha; image composition must explicitly reset it.
        g.setOpacity (1.0f);
        if (juce::approximatelyEqual (pixelScale, 1.0f))
            g.drawImageAt (mascotCache, region.getX(), region.getY());
        else
            g.drawImageTransformed (mascotCache, juce::AffineTransform::scale (1.0f / pixelScale)
                                     .translated ((float) region.getX(), (float) region.getY()));
    }



}

void EndlessSmileInspiredAudioProcessorEditor::drawPanelChrome (juce::Graphics& g) const
{
    const float w = (float) getWidth();
    const auto bounds = getLocalBounds().toFloat();
    // Dark machined chassis, one restrained metallic inner bevel.
    g.setColour (juce::Colour (0xff090a0b));
    g.drawRoundedRectangle (bounds.reduced (6.0f), 9.0f, 5.0f);
    juce::ColourGradient edge (juce::Colour (0xff8e908a).withAlpha (0.66f), 0.0f, 0.0f,
                               juce::Colour (0xff343b3d).withAlpha (0.80f), w, (float) getHeight(), false);
    g.setGradientFill (edge);
    g.drawRoundedRectangle (bounds.reduced (11.0f), 7.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.055f));
    g.drawRoundedRectangle (bounds.reduced (14.0f), 5.0f, 0.8f);

    // Footer: title, short accent rule and subtitle, all kept clear of the inner frame line.
    g.setColour (juce::Colour (0xffe9e2cf).withAlpha (0.92f));
    const float footerScale = juce::jlimit (0.70f, 1.32f, (float) getHeight() / 459.0f);
    const auto fp = [footerScale] (float v) { return juce::roundToInt (v * footerScale); };
    const int footerBottom = getHeight() - 16;
    // Warm ivory wordmark; the narrow bronze rule ties it to the navigation hardware.
    g.setFont (juce::Font (juce::FontOptions (24.0f * footerScale, juce::Font::bold)));
    const int brandX = juce::jmax (20, fp (26));
    const int brandY = footerBottom - fp (46);
    g.setColour (juce::Colours::black.withAlpha (0.65f));
    g.drawText ("SKELL SMILE", brandX + 1, brandY + 1,
                juce::roundToInt (w * 0.46f), fp (28), juce::Justification::centredLeft, true);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffaf1dc), 0.0f, (float) brandY,
                                             juce::Colour (0xffb8ad98), 0.0f, (float) (brandY + fp (28)), false));
    g.drawText ("SKELL SMILE", brandX, brandY,
                juce::roundToInt (w * 0.46f), fp (28), juce::Justification::centredLeft, true);
    g.setColour (juce::Colour (0xffb6a17a).withAlpha (0.88f));
    g.fillRect ((float) juce::jmax (21, fp (27)), (float) (footerBottom - fp (17)), 44.0f * footerScale, 2.0f);
    g.setColour (juce::Colour (0xffddd8d0).withAlpha (0.78f));
    g.setFont (juce::Font (juce::FontOptions (9.5f * footerScale, juce::Font::bold)));
    g.drawText ("SKELLY AUDIO  |  BUILD-UP / TRANSITION EFFECT",
                juce::jmax (20, fp (26)), footerBottom - fp (14), getWidth() - 52, fp (12), juce::Justification::centredLeft);
}

void EndlessSmileInspiredAudioProcessorEditor::drawMascot (juce::Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight();
    const float t = juce::jlimit (0.0f, 1.0f, animatedIntensity);
    const float ease = t * t * (3.0f - 2.0f * t);
    const float faceR = juce::jmin (w * 0.125f, h * 0.208f);
    const float bounceX = std::sin (animationPhase * 0.83f) * faceR * 0.010f * ease;
    const float bounceY = std::cos (animationPhase * 1.17f) * faceR * 0.012f * ease;
    const float faceCX = w * 0.758f + bounceX;
    const float faceCY = h * juce::jmap (ease, 0.535f, 0.515f) + bounceY;
    const float torsoTop = faceCY + faceR * (0.70f - 0.025f * ease);
    const float torsoBottom = h * (0.835f + 0.020f * ease);
    const float legBottom = h * (0.915f + 0.012f * ease);   // ankle
    const float shoeBottom = legBottom + h * (0.024f + 0.002f * ease);

    // A tiny intensity-weighted squash/stretch gives the vector mascot some
    // physical spring without changing the host's control positions.
    const float squashPulse = std::sin (animationPhase * 2.0f) * 0.012f * ease;
    const float characterScaleX = 1.0f + 0.014f * ease + squashPulse;
    const float characterScaleY = 1.0f - 0.008f * ease - squashPulse * 0.75f;
    g.saveState();
    g.addTransform (juce::AffineTransform::scale (characterScaleX, characterScaleY, faceCX, faceCY));

    // ---- Skeleton character ------------------------------------------------
    // Original bone-and-skull mascot. The same intensity morph drives it: slumped,
    // tilted skull with a frown and drooping arms at zero; raised arms, wide-open
    // sockets and a big toothy grin at maximum.
    // Corruption turns the bones toxic and sends veins creeping up the skull.
    const float infection = (float) corruption.getValue();
    const juce::Colour infectGlow = skin (0xff9be07a);
    const juce::Colour boneLight = juce::Colour (0xffeee6d2).interpolatedWith (infectGlow, infection * 0.60f);
    const juce::Colour boneShade = juce::Colour (0xffbfb49a).interpolatedWith (skin (0xff4a8a2a), infection * 0.60f);
    const juce::Colour boneEdge = juce::Colour (0xff6b6150).interpolatedWith (skin (0xff1f4d12), infection * 0.60f);
    const juce::Colour socketDark (0xff1b181c);

    const auto drawBone = [&g, boneLight, boneEdge] (float x1, float y1, float x2, float y2, float thickness)
    {
        g.setColour (juce::Colours::black.withAlpha (0.25f));
        g.drawLine (x1 + 1.5f, y1 + 1.5f, x2 + 1.5f, y2 + 1.5f, thickness + 3.0f);
        g.setColour (boneEdge);
        g.drawLine (x1, y1, x2, y2, thickness + 1.6f);
        g.setColour (boneLight);
        g.drawLine (x1, y1, x2, y2, thickness - 0.8f);
        const float r = thickness * 0.78f;
        for (const juce::Point<float> pt : { juce::Point<float> (x1, y1), juce::Point<float> (x2, y2) })
        {
            g.setColour (boneEdge);
            g.fillEllipse (pt.x - r - 0.8f, pt.y - r - 0.8f, (r + 0.8f) * 2.0f, (r + 0.8f) * 2.0f);
            g.setColour (boneLight);
            g.fillEllipse (pt.x - r, pt.y - r, r * 2.0f, r * 2.0f);
        }
    };

    const auto cubicAt = [] (float u, juce::Point<float> a, juce::Point<float> b,
                             juce::Point<float> c, juce::Point<float> d)
    {
        const float m = 1.0f - u;
        return a * (m * m * m) + b * (3.0f * m * m * u) + c * (3.0f * m * u * u) + d * (u * u * u);
    };

    // Ground shadow.
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillEllipse (faceCX - faceR * 0.70f, shoeBottom - 3.0f, faceR * 1.40f, 9.0f);

    // Legs: femur, shin and a proper foot with toe divisions.
    for (int side = -1; side <= 1; side += 2)
    {
        const float sd = (float) side;
        const float legX = faceCX + sd * faceR * 0.17f;
        const float hipY = torsoBottom - 4.0f;
        const float kneeY = hipY + (legBottom - hipY) * 0.48f;
        drawBone (legX, hipY, legX, kneeY, 6.6f);
        drawBone (legX, kneeY, legX, legBottom, 5.4f);

        const float footLen = faceR * 0.34f;
        const float footX = side < 0 ? legX - footLen + 5.0f : legX - 5.0f;
        const float footTop = legBottom - 1.0f;
        const float footH = juce::jmax (7.0f, shoeBottom - legBottom);
        g.setColour (boneEdge);
        g.fillRoundedRectangle (footX - 0.8f, footTop - 0.8f, footLen + 1.6f, footH + 1.6f, 4.5f);
        g.setColour (boneLight);
        g.fillRoundedRectangle (footX, footTop, footLen, footH, 3.8f);
        g.setColour (boneEdge.withAlpha (0.55f));
        for (int toe = 1; toe <= 3; ++toe)
        {
            const float f = 0.12f * (float) toe + 0.04f;
            const float tx = side < 0 ? footX + footLen * f : footX + footLen * (1.0f - f);
            g.drawLine (tx, footTop + footH * 0.30f, tx, footTop + footH - 1.0f, 1.0f);
        }
    }

    // Pelvis.
    const float pelvisY = torsoBottom - 14.0f;
    g.setColour (boneEdge);
    g.fillEllipse (faceCX - faceR * 0.34f - 1.0f, pelvisY - 1.0f, faceR * 0.68f + 2.0f, 18.0f);
    g.setColour (boneLight);
    g.fillEllipse (faceCX - faceR * 0.34f, pelvisY, faceR * 0.68f, 16.0f);
    g.setColour (socketDark);
    g.fillEllipse (faceCX - faceR * 0.075f, pelvisY + 4.0f, faceR * 0.15f, 8.0f);

    // Ribcage: dark cavity, four rib pairs, then the spine on top.
    const float visibleTorsoTop = faceCY + faceR * 0.93f;
    const float cageTop = visibleTorsoTop - 2.0f;
    g.setColour (socketDark.withAlpha (0.62f));
    g.fillEllipse (faceCX - faceR * 0.44f, cageTop, faceR * 0.88f, (pelvisY + 2.0f) - cageTop);

    for (int rib = 0; rib < 4; ++rib)
    {
        const float ribY = visibleTorsoTop + (pelvisY - visibleTorsoTop) * (0.08f + 0.22f * (float) rib);
        const float ribHalfWidth = faceR * (0.44f - 0.03f * (float) rib);
        for (int side = -1; side <= 1; side += 2)
        {
            const float sd = (float) side;
            juce::Path ribPath;
            ribPath.startNewSubPath (faceCX + sd * 3.0f, ribY);
            ribPath.cubicTo (faceCX + sd * ribHalfWidth * 0.60f, ribY - 4.0f,
                             faceCX + sd * ribHalfWidth, ribY,
                             faceCX + sd * ribHalfWidth * 0.92f, ribY + faceR * 0.10f);
            strokeRoundedPath (g, ribPath, boneEdge, 5.2f);
            strokeRoundedPath (g, ribPath, boneLight, 3.6f);
        }
    }
    for (float vy = torsoTop; vy < pelvisY; vy += 7.5f)
    {
        g.setColour (boneEdge);
        g.fillEllipse (faceCX - 4.4f, vy - 4.4f, 8.8f, 8.8f);
        g.setColour (boneLight);
        g.fillEllipse (faceCX - 3.6f, vy - 3.6f, 7.2f, 7.2f);
    }

    // Arms: the same intensity morph as before (drooped at zero, raised at maximum),
    // drawn as upper-arm and forearm bones with a splayed, four-finger hand.
    const float handY = juce::jmap (ease, faceCY + faceR * 0.90f, h * 0.075f);
    const float shoulderY = faceCY + faceR * (0.43f - 0.035f * ease);
    const float leftShoulderX = faceCX - faceR * 0.67f;
    const float rightShoulderX = faceCX + faceR * 0.67f;
    const float handSpread = 1.10f + 0.10f * ease;
    const float armSway = std::sin (animationPhase * 1.65f) * faceR * 0.025f * ease;
    const float leftHandX = faceCX - faceR * handSpread - armSway;
    const float rightHandX = faceCX + faceR * handSpread + armSway;
    const float armControlY1 = faceCY + faceR * (0.76f - 0.49f * ease);
    const float armControlY2 = handY + faceR * (-0.015f + 0.69f * ease);

    const auto drawArm = [&] (juce::Point<float> p0, juce::Point<float> p1,
                              juce::Point<float> p2, juce::Point<float> p3)
    {
        const juce::Point<float> elbow = cubicAt (0.5f, p0, p1, p2, p3);
        drawBone (p0.x, p0.y, elbow.x, elbow.y, 8.5f + 1.0f * ease);
        drawBone (elbow.x, elbow.y, p3.x, p3.y, 7.0f + 1.0f * ease);

        juce::Point<float> dir = p3 - elbow;
        const float len = std::sqrt (dir.x * dir.x + dir.y * dir.y);
        if (len > 0.001f)
            dir = dir / len;

        for (int k = 0; k < 4; ++k)
        {
            const float a = ((float) k - 1.5f) * 0.30f;
            const float c = std::cos (a);
            const float s = std::sin (a);
            const juce::Point<float> fd (dir.x * c - dir.y * s, dir.x * s + dir.y * c);
            const float fingerLength = faceR * ((k == 0 || k == 3) ? 0.115f : 0.135f);
            drawBone (p3.x, p3.y, p3.x + fd.x * fingerLength, p3.y + fd.y * fingerLength, 3.2f);
        }
    };

    drawArm ({ leftShoulderX, shoulderY },
             { faceCX - faceR * (0.88f + 0.11f * ease), armControlY1 },
             { leftHandX + faceR * 0.13f, armControlY2 },
             { leftHandX, handY });
    drawArm ({ rightShoulderX, shoulderY },
             { faceCX + faceR * (0.88f + 0.11f * ease), armControlY1 },
             { rightHandX - faceR * 0.13f, armControlY2 },
             { rightHandX, handY });

    // ---- Skull (tilted forward when miserable) -----------------------------
    const float headTilt = 0.075f * (1.0f - ease) + std::sin (animationPhase * 1.3f) * 0.018f * ease;
    g.saveState();
    g.addTransform (juce::AffineTransform::rotation (headTilt, faceCX, faceCY + faceR * 0.75f));

    g.setColour (juce::Colours::black.withAlpha (0.26f));
    g.fillEllipse (faceCX - faceR + 5.0f, faceCY - faceR + 8.0f, faceR * 2.0f, faceR * 2.0f);

    juce::ColourGradient skull (juce::Colour (0xfffbf6ea).interpolatedWith (infectGlow, infection * 0.55f), faceCX - faceR * 0.45f, faceCY - faceR * 0.55f,
                                boneShade, faceCX + faceR * 0.85f, faceCY + faceR * 0.85f, true);
    g.setGradientFill (skull);
    g.fillEllipse (faceCX - faceR, faceCY - faceR, faceR * 2.0f, faceR * 2.0f);
    g.setColour (boneEdge);
    g.drawEllipse (faceCX - faceR, faceCY - faceR, faceR * 2.0f, faceR * 2.0f, 2.4f);

    // Soft sheen and faint jaw lines (drawn before the mouth so it covers them).
    juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.38f),
                                faceCX - faceR * 0.40f, faceCY - faceR * 0.62f,
                                juce::Colours::white.withAlpha (0.0f),
                                faceCX + faceR * 0.02f, faceCY - faceR * 0.62f, true);
    g.saveState();
    juce::Path skullClip;
    skullClip.addEllipse (faceCX - faceR, faceCY - faceR, faceR * 2.0f, faceR * 2.0f);
    g.reduceClipRegion (skullClip, juce::AffineTransform());
    g.setGradientFill (sheen);
    g.fillEllipse (faceCX - faceR * 0.80f, faceCY - faceR * 0.95f, faceR * 0.80f, faceR * 0.60f);
    g.restoreState();
    for (int side = -1; side <= 1; side += 2)
    {
        const float sd = (float) side;
        juce::Path jaw;
        jaw.startNewSubPath (faceCX + sd * faceR * 0.80f, faceCY + faceR * 0.10f);
        jaw.quadraticTo (faceCX + sd * faceR * 0.78f, faceCY + faceR * 0.55f,
                         faceCX + sd * faceR * 0.30f, faceCY + faceR * 0.84f);
        strokeRoundedPath (g, jaw, boneEdge.withAlpha (0.35f), 1.5f);
    }

    // A small crack and cheekbone shading give the skull some character.
    juce::Path crack;
    crack.startNewSubPath (faceCX + faceR * 0.18f, faceCY - faceR * 0.985f);
    crack.lineTo (faceCX + faceR * 0.10f, faceCY - faceR * 0.86f);
    crack.lineTo (faceCX + faceR * 0.20f, faceCY - faceR * 0.76f);
    crack.lineTo (faceCX + faceR * 0.12f, faceCY - faceR * 0.64f);
    strokeRoundedPath (g, crack, boneEdge.withAlpha (0.70f), 1.6f);
    g.setColour (boneShade.withAlpha (0.28f));
    g.fillEllipse (faceCX - faceR * 0.80f, faceCY + faceR * 0.02f, faceR * 0.36f, faceR * 0.22f);
    g.fillEllipse (faceCX + faceR * 0.44f, faceCY + faceR * 0.02f, faceR * 0.36f, faceR * 0.22f);

    // Corruption: veins of the infection creep up the skull as the slider rises.
    if (infection > 0.02f)
    {
        const juce::Colour veinColour = skin (0xff4dff2a);
        const float veinData[6][5][2] {
            { { -0.50f, 0.52f }, { -0.62f, 0.30f }, { -0.52f, 0.05f }, { -0.62f, -0.20f }, { -0.50f, -0.45f } },
            { { 0.50f, 0.52f }, { 0.60f, 0.28f }, { 0.52f, 0.02f }, { 0.62f, -0.22f }, { 0.48f, -0.46f } },
            { { -0.22f, 0.56f }, { -0.34f, 0.38f }, { -0.28f, 0.20f }, { -0.38f, 0.02f }, { -0.30f, -0.16f } },
            { { 0.22f, 0.56f }, { 0.34f, 0.40f }, { 0.26f, 0.22f }, { 0.36f, 0.05f }, { 0.28f, -0.12f } },
            { { -0.12f, -0.62f }, { -0.20f, -0.50f }, { -0.10f, -0.38f }, { -0.18f, -0.28f }, { -0.08f, -0.20f } },
            { { 0.14f, -0.64f }, { 0.22f, -0.52f }, { 0.12f, -0.40f }, { 0.20f, -0.30f }, { 0.10f, -0.22f } }
        };
        const float reach = infection * 4.0f;   // how many of the four segments of each vein are drawn
        for (const auto& vein : veinData)
        {
            juce::Path path;
            for (int k = 0; k < 5; ++k)
            {
                const float px = faceCX + vein[k][0] * faceR;
                const float py = faceCY + vein[k][1] * faceR;
                if (k == 0)
                {
                    path.startNewSubPath (px, py);
                }
                else if ((float) k <= reach)
                {
                    path.lineTo (px, py);
                }
                else
                {
                    if ((float) (k - 1) < reach)
                    {
                        const float qx = faceCX + vein[k - 1][0] * faceR;
                        const float qy = faceCY + vein[k - 1][1] * faceR;
                        const float f = reach - (float) (k - 1);
                        path.lineTo (qx + (px - qx) * f, qy + (py - qy) * f);
                    }
                    break;
                }
            }
            strokeRoundedPath (g, path, veinColour.withAlpha (0.35f * infection), faceR * 0.05f);
            strokeRoundedPath (g, path, veinColour.withAlpha (0.85f * infection), faceR * 0.016f);
        }
    }

    // Eye sockets: bigger and rounder as intensity rises; lids droop when miserable.
    const float eyeW = faceR * (0.16f + 0.09f * ease) * (1.0f + 0.15f * startle);
    const float eyeH = faceR * (0.155f + 0.300f * ease) * (1.0f + 0.30f * startle);
    const float eyeY = faceCY - faceR * (0.325f + 0.030f * ease);
    const float eyeOffset = faceR * 0.43f;
    const float lidAmount = (1.0f - startle) * juce::jmax (0.64f * (1.0f - ease) * (1.0f - ease),
                                        0.98f * blinkAmount * (1.0f - 0.85f * ease));
    for (int side = -1; side <= 1; side += 2)
    {
        const float sd = (float) side;
        const float eyeCX = faceCX + sd * eyeOffset;
        const float ex = eyeCX - eyeW * 0.5f;
        const float eyeCY = eyeY + eyeH * 0.5f;
        const float eyeTilt = sd * (0.04f + 0.14f * ease);

        juce::Path socket;
        socket.addEllipse (ex, eyeY, eyeW, eyeH);
        socket.applyTransform (juce::AffineTransform::rotation (eyeTilt, eyeCX, eyeCY));
        g.setColour (socketDark);
        g.fillPath (socket);

        // A small pale glint in each socket; it sits low when miserable.
        const float glintR = eyeW * 0.11f;
        const float glintY = eyeCY + eyeH * (0.10f * (1.0f - ease) - 0.06f * ease);
        g.setColour (juce::Colour (0xffe9fbff).interpolatedWith (skin (0xff4dff2a), infection).withAlpha (0.92f));
        g.fillEllipse (eyeCX - glintR, glintY - glintR, glintR * 2.0f, glintR * 2.0f);

        if (lidAmount > 0.01f)
        {
            const float lidY = eyeY + eyeH * lidAmount;
            g.saveState();
            g.reduceClipRegion (socket, juce::AffineTransform());
            g.setColour (boneLight);
            g.fillRect (eyeCX - eyeW, eyeY - eyeH * 0.5f, eyeW * 2.0f, lidY - (eyeY - eyeH * 0.5f));
            g.setColour (boneEdge);
            g.drawLine (eyeCX - eyeW, lidY, eyeCX + eyeW, lidY, 1.6f);
            g.restoreState();
        }
        g.setColour (boneEdge);
        g.strokePath (socket, juce::PathStrokeType (1.6f));

        // Brow ridge: inner end raised when sad, outer end raised when happy.
        const float browY = eyeY - faceR * (0.06f + 0.05f * ease);
        juce::Path brow;
        brow.startNewSubPath (eyeCX - sd * eyeW * 0.62f, browY - faceR * 0.07f * (1.0f - ease));
        brow.quadraticTo (eyeCX, browY - faceR * (0.05f + 0.025f * ease),
                          eyeCX + sd * eyeW * 0.62f, browY + faceR * 0.01f * (1.0f - ease));
        strokeRoundedPath (g, brow, boneEdge.withAlpha (0.75f), 2.2f);
    }

    // Nasal cavity.
    juce::Path nose;
    nose.startNewSubPath (faceCX, faceCY - faceR * 0.02f);
    nose.quadraticTo (faceCX - faceR * 0.03f, faceCY + faceR * 0.05f,
                      faceCX - faceR * 0.085f, faceCY + faceR * 0.14f);
    nose.lineTo (faceCX, faceCY + faceR * 0.105f);
    nose.lineTo (faceCX + faceR * 0.085f, faceCY + faceR * 0.14f);
    nose.quadraticTo (faceCX + faceR * 0.03f, faceCY + faceR * 0.05f,
                      faceCX, faceCY - faceR * 0.02f);
    nose.closeSubPath();
    g.setColour (socketDark);
    g.fillPath (nose);

    // Mouth: a stitched frown at zero, turning to a smile and then a wide toothy grin.
    const float mouthHalfWidth = faceR * (0.43f + 0.35f * ease);
    const float mouthTopY = faceCY + faceR * (0.205f + 0.012f * t);
    const float openT = juce::jlimit (0.0f, 1.0f, (t - 0.18f) / 0.82f);
    const float mouthDepth = faceR * (0.04f + 0.44f * openT);

    if (t < 0.30f)
    {
        const float frownAmount = 1.0f - juce::jlimit (0.0f, 1.0f, t / 0.30f);
        const float cornerY = mouthTopY + faceR * 0.065f * frownAmount;
        const float centreY = mouthTopY - faceR * 0.042f * frownAmount
                            + faceR * 0.075f * (1.0f - frownAmount);
        const juce::Point<float> m0 (faceCX - mouthHalfWidth, cornerY);
        const juce::Point<float> m1 (faceCX - mouthHalfWidth * 0.40f, centreY);
        const juce::Point<float> m2 (faceCX + mouthHalfWidth * 0.40f, centreY);
        const juce::Point<float> m3 (faceCX + mouthHalfWidth, cornerY);
        juce::Path closedMouth;
        closedMouth.startNewSubPath (m0);
        closedMouth.cubicTo (m1, m2, m3);
        strokeRoundedPath (g, closedMouth, socketDark, faceR * 0.05f);
        for (int k = 1; k < 10; ++k)
        {
            const juce::Point<float> tp = cubicAt ((float) k / 10.0f, m0, m1, m2, m3);
            g.setColour (socketDark);
            g.drawLine (tp.x, tp.y - faceR * 0.035f, tp.x, tp.y + faceR * 0.035f, 1.4f);
        }
    }
    else
    {
        const float topCurveDepth = faceR * (0.045f + 0.17f * openT);
        const float bottomY = mouthTopY + mouthDepth;
        juce::Path mouth;
        mouth.startNewSubPath (faceCX - mouthHalfWidth, mouthTopY);
        mouth.cubicTo (faceCX - mouthHalfWidth * 0.54f, mouthTopY + topCurveDepth,
                       faceCX + mouthHalfWidth * 0.54f, mouthTopY + topCurveDepth,
                       faceCX + mouthHalfWidth, mouthTopY);
        mouth.cubicTo (faceCX + mouthHalfWidth * 0.84f, bottomY - mouthDepth * 0.08f,
                       faceCX + mouthHalfWidth * 0.43f, bottomY,
                       faceCX, bottomY);
        mouth.cubicTo (faceCX - mouthHalfWidth * 0.43f, bottomY,
                       faceCX - mouthHalfWidth * 0.84f, bottomY - mouthDepth * 0.08f,
                       faceCX - mouthHalfWidth, mouthTopY);
        mouth.closeSubPath();
        g.setColour (socketDark);
        g.fillPath (mouth);
        g.setColour (boneEdge);
        g.strokePath (mouth, juce::PathStrokeType (1.8f));

        const auto drawTooth = [&g, boneLight, boneEdge] (float cxTooth, float topY, float widthTooth, float heightTooth)
        {
            g.setColour (boneLight);
            g.fillRoundedRectangle (cxTooth - widthTooth * 0.5f, topY, widthTooth, heightTooth, 2.0f);
            g.setColour (boneEdge);
            g.drawRoundedRectangle (cxTooth - widthTooth * 0.5f, topY, widthTooth, heightTooth, 2.0f, 0.9f);
        };

        // Upper teeth hang from the top edge (sized to stay inside the opening).
        const float upperEdgeSag = 0.75f * topCurveDepth;
        const float upperToothH = juce::jmax (2.0f, juce::jmin (faceR * (0.07f + 0.05f * openT),
                                                                mouthDepth - upperEdgeSag - 1.0f));
        const int upperCount = 8;
        const float upperToothW = mouthHalfWidth * 1.64f / (float) upperCount - 1.6f;
        for (int i = 0; i < upperCount; ++i)
        {
            const float u = -0.82f + 1.64f * ((float) i + 0.5f) / (float) upperCount;
            const float topY = mouthTopY + upperEdgeSag * (1.0f - u * u);
            drawTooth (faceCX + u * mouthHalfWidth, topY - 1.0f, upperToothW, upperToothH);
        }

        // Lower teeth appear once the jaw is open enough.
        if (mouthDepth > faceR * 0.26f)
        {
            const float lowerToothH = faceR * (0.06f + 0.045f * openT);
            const int lowerCount = 6;
            const float lowerToothW = mouthHalfWidth * 1.24f / (float) lowerCount - 1.6f;
            for (int i = 0; i < lowerCount; ++i)
            {
                const float u = -0.62f + 1.24f * ((float) i + 0.5f) / (float) lowerCount;
                const float edgeY = mouthTopY + mouthDepth * (1.0f - u * u * std::fabs (u));
                drawTooth (faceCX + u * mouthHalfWidth, edgeY - lowerToothH, lowerToothW, lowerToothH + 1.0f);
            }
        }
    }

    g.restoreState();  // end of tilted skull


    // Restore the panel coordinate system before drawing the fixed footer.
    g.restoreState();
}

void EndlessSmileInspiredAudioProcessorEditor::resized()
{
    // Caches are rebuilt lazily in paint(), once the real pixel scale is known.
    backgroundCache = juce::Image();
    fogBottomImage = juce::Image();
    fogTopImage = juce::Image();
    mascotCache = juce::Image();
    mascotNeedsRender = true;

    const auto bounds = getLocalBounds();
    const int dialWidth = juce::jmin (280, juce::roundToInt ((float) bounds.getHeight() * 0.40f));
    // Reserve space for the label below the ring; the hover value sits above it.
    const int dialHeight = dialWidth + 42;
    const int dialX = juce::roundToInt ((float) bounds.getWidth() * 0.39f) - dialWidth / 2
                    + (bounds.getWidth() < 680 ? 5 : 0);
    const int dialY = juce::roundToInt ((float) bounds.getHeight() * 0.055f);
    intensity.setBounds (dialX, dialY, dialWidth, dialHeight);

    const int leftMargin = juce::roundToInt ((float) bounds.getWidth() * 0.044f);
    const int controlWidth = juce::jmin (680, juce::roundToInt ((float) bounds.getWidth() * 0.43f));
    const float compactScale = juce::jlimit (0.70f, 1.0f, (float) bounds.getHeight() / 459.0f);
    const auto px = [compactScale] (float v) { return juce::roundToInt (v * compactScale); };
    // Scale the cassette on larger editors as well, without enlarging the settings panel.
    const float cassetteScale = juce::jlimit (0.70f, 1.32f, (float) bounds.getHeight() / 459.0f);
    const auto cp = [cassetteScale] (float v) { return juce::roundToInt (v * cassetteScale); };
    const int presetY = juce::jmin (juce::roundToInt ((float) bounds.getHeight() * 0.69f), bounds.getHeight() - cp (142));
    preset.setBounds (leftMargin + cp (44), presetY + 1, controlWidth - cp (88), cp (68));
    previousPresetButton.setBounds (leftMargin - cp (18), presetY + cp (9), cp (62), cp (52));
    nextPresetButton.setBounds (leftMargin + controlWidth - cp (44), presetY + cp (9), cp (62), cp (52));

    const int moonR = juce::roundToInt ((float) getHeight() * 0.072f);
    const int moonX = juce::roundToInt ((float) getWidth() * 0.558f);
    const int moonY = juce::roundToInt ((float) getHeight() * 0.17f);
    moonButton.setBounds (moonX - moonR, moonY - moonR, moonR * 2, moonR * 2);
    if (! settingsCustomized) settingsBounds = { px (14), px (34), juce::jmin (px (160), dialX - px (24)), px (126) };
    layoutSettings (settingsBounds);
}

void EndlessSmileInspiredAudioProcessorEditor::layoutSettings (juce::Rectangle<int> requested)
{
    constexpr int margin = 12;
    const int maxW = juce::jmax (120, juce::jmin (380, getWidth() - margin * 2));
    const int maxH = juce::jmax (100, juce::jmin (280, getHeight() - margin * 2));
    const int w = juce::jlimit (120, maxW, requested.getWidth());
    const int h = juce::jlimit (100, maxH, requested.getHeight());
    const int x = juce::jlimit (margin, juce::jmax (margin, getWidth() - w - margin), requested.getX());
    const int y = juce::jlimit (margin, juce::jmax (margin, getHeight() - h - margin), requested.getY());
    const auto previous = settingsBounds;
    settingsBounds = { x, y, w, h };
    settingsPanel.setBounds (settingsBounds);
    const int pad = juce::jlimit (6, 10, w / 20), px = x + pad, pw = w - pad * 2;
    const int header = juce::jlimit (21, 30, h / 5);
    const int rowH = juce::jlimit (16, 30, (h - header - 32) / 3);
    syncButton.setBounds (px, y + header, (pw - 4) / 2, rowH);
    liteButton.setBounds (px + (pw + 4) / 2, y + header, (pw - 4) / 2, rowH);
    skinButton.setBounds (px, y + header + rowH + 3, pw, rowH);
    const int sliderH = juce::jlimit (16, 24, h / 6);
    corruption.setBounds (px, y + h - sliderH - 5, pw - 12, sliderH);
    if (settingsOpen) repaint (previous.getUnion (settingsBounds).expanded (2));
}

void EndlessSmileInspiredAudioProcessorEditor::SettingsPanel::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff222526), 0.0f, 0.0f,
                                            juce::Colour (0xff101213), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 8.0f);
    g.setColour (juce::Colour (0xff8e9189).withAlpha (0.72f));
    g.drawRoundedRectangle (b.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (juce::Colour (0xffe9e2cf));
    const int header = juce::jlimit (21, 30, getHeight() / 5);
    const int sliderH = juce::jlimit (16, 24, getHeight() / 6);
    g.setFont (juce::Font (juce::FontOptions (juce::jlimit (9.0f, 11.0f, (float) getWidth() / 15.0f), juce::Font::bold)));
    g.drawText ("SETTINGS", 8, 1, getWidth() - 38, header - 2, juce::Justification::centredLeft);
    g.setFont (juce::Font (juce::FontOptions (juce::jlimit (8.0f, 10.0f, (float) getWidth() / 16.0f), juce::Font::bold)));
    g.drawText ("CORRUPTION", 9, getHeight() - sliderH - 17, getWidth() - 18, 12, juce::Justification::centredLeft);
    const float right = (float) getWidth(), bottom = (float) getHeight();
    g.setColour (juce::Colour (0xffbbbdb8));
    g.drawLine (right - 21.0f, 12.0f, right - 12.0f, 21.0f, 1.3f);
    g.drawLine (right - 21.0f, 21.0f, right - 12.0f, 12.0f, 1.3f);
    for (int i = 0; i < 3; ++i)
    {
        const float d = 5.0f + (float) i * 4.0f;
        g.drawLine (right - d, bottom - 3.0f, right - 3.0f, bottom - d, 1.0f);
    }
}

void EndlessSmileInspiredAudioProcessorEditor::SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    dragMode = 0;
    const auto pos = e.getPosition();
    if (pos.y < juce::jlimit (21, 30, getHeight() / 5) && pos.x >= getWidth() - 31) { editor.setSettingsOpen (false); return; }
    if (pos.x >= getWidth() - 20 && pos.y >= getHeight() - 20) dragMode = 2;
    else if (pos.y < juce::jlimit (21, 30, getHeight() / 5)) dragMode = 1;
    startBounds = editor.settingsBounds;
    startPoint = e.getScreenPosition();
}

void EndlessSmileInspiredAudioProcessorEditor::SettingsPanel::mouseDrag (const juce::MouseEvent& e)
{
    const auto delta = e.getScreenPosition() - startPoint;
    if (dragMode != 0) editor.settingsCustomized = true;
    if (dragMode == 1) editor.layoutSettings (startBounds.translated (delta.x, delta.y));
    else if (dragMode == 2) editor.layoutSettings (startBounds.withSize (startBounds.getWidth() + delta.x, startBounds.getHeight() + delta.y));
}

void EndlessSmileInspiredAudioProcessorEditor::setSettingsOpen (bool open)
{
    settingsOpen = open;
    moonButton.setToggleState (open, juce::dontSendNotification);
    settingsPanel.setVisible (open);
    if (open) settingsPanel.toFront (false);
    for (auto* control : { static_cast<juce::Component*> (&syncButton), static_cast<juce::Component*> (&liteButton),
                          static_cast<juce::Component*> (&skinButton), static_cast<juce::Component*> (&corruption) })
    {
        control->setVisible (open);
        if (open) control->toFront (false);
    }
    repaint (settingsBounds.expanded (2));
    moonButton.repaint();
}

void EndlessSmileInspiredAudioProcessorEditor::buildFogTexture()
{
    // A small, horizontally tileable fog texture. Every u-dependent term uses a whole
    // number of cycles, so the left and right edges meet seamlessly when it scrolls.
    constexpr int fw = 512;
    constexpr int fh = 96;
    const float twoPi = juce::MathConstants<float>::twoPi;
    fogTexture = juce::Image (juce::Image::ARGB, fw, fh, true);
    juce::Image::BitmapData data (fogTexture, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < fh; ++y)
    {
        const float v = (float) y / (float) fh;
        const float edge = std::sin (juce::MathConstants<float>::pi * v);
        for (int x = 0; x < fw; ++x)
        {
            const float u = (float) x / (float) fw;
            float n = 0.50f * std::sin (twoPi * (2.0f * u + 0.10f * std::sin (twoPi * (v + 0.3f))) + 1.3f);
            n += 0.32f * std::sin (twoPi * (3.0f * u + 0.15f) + 4.0f * v + 0.7f);
            n += 0.22f * std::sin (twoPi * (5.0f * u) - 5.0f * v + 2.1f);
            n += 0.15f * std::sin (twoPi * (8.0f * u + 0.37f) + 7.0f * v);
            float d = juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * n);
            d = d * d * (3.0f - 2.0f * d);
            data.setPixelColour (x, y, juce::Colour::fromFloatRGBA (0.66f, 0.74f, 0.80f,
                                                                    juce::jlimit (0.0f, 1.0f, d * edge)));
        }
    }
}

void EndlessSmileInspiredAudioProcessorEditor::applySkin()
{
    const SkinDef& def = skinDefs[skinIndex];
    lookAndFeel.setSkinIndex (skinIndex);
    mascotNeedsRender = true;
    lookAndFeel.setColour (juce::PopupMenu::backgroundColourId, skin (0xff0e1913));
    lookAndFeel.setColour (juce::PopupMenu::highlightedBackgroundColourId, skin (0xff365e48));
    lookAndFeel.setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xfff5f0e5));
    lookAndFeel.setColour (juce::PopupMenu::headerTextColourId, skin (0xffbff7d0));
    preset.setColour (juce::ComboBox::backgroundColourId, skin (0xff35b862));
    preset.setColour (juce::ComboBox::outlineColourId, skin (0xff17622f));
    skinButton.setButtonText (juce::String ("SKIN: ") + def.name);
    preset.repaint();
    moonButton.repaint();
    syncButton.repaint();
    liteButton.repaint();
    corruption.repaint();
    backgroundCache = juce::Image();
    repaint();
}

void EndlessSmileInspiredAudioProcessorEditor::saveUiState()
{
    owner.state.state.setProperty ("lite", liteMode, nullptr);
    owner.state.state.setProperty ("skin", skinIndex, nullptr);
}

juce::Rectangle<int> EndlessSmileInspiredAudioProcessorEditor::getBatBounds() const
{
    const float moonR = (float) getHeight() * 0.072f;
    return { juce::roundToInt ((float) getWidth() * 0.558f - moonR * 2.2f),
             juce::roundToInt ((float) getHeight() * 0.17f - moonR * 2.2f),
             juce::roundToInt (moonR * 5.8f), juce::roundToInt (moonR * 4.0f) };
}

void EndlessSmileInspiredAudioProcessorEditor::drawBats (juce::Graphics& g) const
{
    if (liteMode)
        return;

    // Wing beats are locked to the host beat (two flaps per beat), so the bats keep time.
    const float w = (float) getWidth(), h = (float) getHeight();
    const float moonX = w * 0.558f, moonY = h * 0.17f, moonR = h * 0.072f;
    const float twoPi = juce::MathConstants<float>::twoPi;
    const auto bat = [&] (float bx, float by, float size, float offset)
    {
        const float flap = std::sin (beatPhase * twoPi * 2.0f + offset);
        const float lift = size * (0.30f + 0.60f * flap);
        const float bob = std::sin (beatPhase * twoPi + offset) * size * 0.35f;
        by += bob;
        juce::Path wings;
        wings.startNewSubPath (bx - size, by - size * 0.15f - lift * 0.3f);
        wings.quadraticTo (bx - size * 0.55f, by - size * 0.75f - lift, bx, by);
        wings.quadraticTo (bx + size * 0.55f, by - size * 0.75f - lift, bx + size, by - size * 0.15f - lift * 0.3f);
        wings.quadraticTo (bx + size * 0.5f, by + size * 0.10f, bx, by + size * 0.35f);
        wings.quadraticTo (bx - size * 0.5f, by + size * 0.10f, bx - size, by - size * 0.15f - lift * 0.3f);
        wings.closeSubPath();
        g.setColour (juce::Colour (0xff04060a));
        g.fillPath (wings);
    };
    bat (moonX + moonR * 1.5f, moonY - moonR * 0.4f, h * 0.020f, 0.0f);
    bat (moonX - moonR * 0.9f, moonY - moonR * 1.5f, h * 0.014f, 1.7f);
    bat (moonX + moonR * 2.5f, moonY + moonR * 0.9f, h * 0.012f, 3.1f);
}

juce::Rectangle<int> EndlessSmileInspiredAudioProcessorEditor::getFogBottomBand() const
{
    return { 0, juce::roundToInt ((float) getHeight() * 0.60f),
             getWidth(), juce::roundToInt ((float) getHeight() * 0.38f) };
}

juce::Rectangle<int> EndlessSmileInspiredAudioProcessorEditor::getFogTopBand() const
{
    return { 0, juce::roundToInt ((float) getHeight() * 0.04f),
             getWidth(), juce::roundToInt ((float) getHeight() * 0.20f) };
}

void EndlessSmileInspiredAudioProcessorEditor::ensureFogImages()
{
    if (! fogTexture.isValid() || getWidth() <= 0 || getHeight() <= 0)
        return;

    const int widthPx = juce::roundToInt ((float) getWidth() * pixelScale);
    if (fogBottomImage.isValid() && fogTopImage.isValid()
        && juce::approximatelyEqual (fogImageScale, pixelScale) && fogImageWidth == widthPx)
        return;

    // Stretch the small tileable texture to the full window width once, so scrolling it
    // later never needs any scaling or filtering.
    const auto makeBand = [&] (juce::Rectangle<int> band)
    {
        const int heightPx = juce::jmax (1, juce::roundToInt ((float) band.getHeight() * pixelScale));
        juce::Image image (juce::Image::ARGB, widthPx, heightPx, true);
        juce::Graphics ig (image);
        ig.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        ig.drawImage (fogTexture, 0, 0, widthPx, heightPx,
                      0, 0, fogTexture.getWidth(), fogTexture.getHeight());
        return image;
    };
    fogBottomImage = makeBand (getFogBottomBand());
    fogTopImage = makeBand (getFogTopBand());
    fogImageScale = pixelScale;
    fogImageWidth = widthPx;
    skipCostSample = true;
}

void EndlessSmileInspiredAudioProcessorEditor::drawFog (juce::Graphics& g)
{
    if (! liteMode && fogBottomImage.isValid() && fogTopImage.isValid())
    {
        // Keep atmospheric fog behind the hardware and character, not over their contrast.
        const auto drawLayer = [&] (const juce::Image& image, juce::Rectangle<int> band,
                                    float offset, float opacity)
        {
            if (! g.clipRegionIntersects (band))
                return;
            const int widthPx = image.getWidth();
            const int shiftPx = juce::roundToInt (offset * (float) widthPx) % widthPx;
            g.setOpacity (opacity);
            for (int copy = 0; copy < 2; ++copy)
            {
                const float xLogical = (float) (copy * widthPx - shiftPx) / pixelScale;
                g.drawImageTransformed (image, juce::AffineTransform::scale (1.0f / pixelScale)
                                                   .translated (xLogical, (float) band.getY()));
            }
        };
        drawLayer (fogBottomImage, getFogBottomBand(), fogOffsetA, 0.16f);
        drawLayer (fogTopImage, getFogTopBand(), fogOffsetB, 0.08f);
        g.setOpacity (1.0f);
    }

}

void EndlessSmileInspiredAudioProcessorEditor::paintOverChildren (juce::Graphics& g)
{
    juce::ignoreUnused (g);
    // Measure how long this whole repaint pass took (background, controls, mascot and fog).
    const float cost = (float) (juce::Time::getMillisecondCounterHiRes() - paintStartMs);
    if (skipCostSample)
        skipCostSample = false;        // the pass that built the caches is not representative
    else
        paintPeakMs = juce::jmax (cost, paintPeakMs);
}

void EndlessSmileInspiredAudioProcessorEditor::rebuildBackgroundCache (float scale)
{
    if (getWidth() <= 0 || getHeight() <= 0)
        return;

    const float w = (float) getWidth();
    const float h = (float) getHeight();
    backgroundCache = juce::Image (juce::Image::RGB, juce::roundToInt (w * scale),
                                   juce::roundToInt (h * scale), true);
    backgroundCacheScale = scale;
    juce::Graphics g (backgroundCache);
    g.addTransform (juce::AffineTransform::scale (scale));

    const SceneStyle& sc = sceneStyles[juce::jlimit (0, 4, sceneIndex)];
    const auto C = [this, accent = (sceneIndex == 4)] (juce::uint32 argb)
    {
        const auto colour = accent ? skin (argb) : juce::Colour (argb);
        return skinIndex == 3 ? colour.withMultipliedSaturation (0.0f) : colour;
    };

    if (liteMode)
    {
        // Pencil-ink scene: flat dark paper, a few hairline outlines, no gradients, glow or fog.
        g.fillAll (juce::Colour (0xff0b0c0e));
        const juce::Colour pencil (0xffd9d4c4);
        juce::Random pencilRandom (5);
        for (int i = 0; i < 40; ++i)
        {
            g.setColour (pencil.withAlpha (0.10f + pencilRandom.nextFloat() * 0.25f));
            g.fillEllipse (pencilRandom.nextFloat() * w, pencilRandom.nextFloat() * h * 0.6f, 1.2f, 1.2f);
        }
        const float inkMoonX = w * 0.558f, inkMoonY = h * 0.17f, inkMoonR = h * 0.072f;
        drawLunarSurface (g, inkMoonX, inkMoonY, inkMoonR, scale, pencil, juce::Colour (0xff515251));

        const float inkGround = h * 0.91f;
        juce::Path groundLine;
        groundLine.startNewSubPath (0.0f, h * 0.925f);
        groundLine.cubicTo (w * 0.28f, h * 0.885f, w * 0.60f, h * 0.945f, w, h * 0.90f);
        g.setColour (pencil.withAlpha (0.55f));
        g.strokePath (groundLine, juce::PathStrokeType (1.2f));

        const float stoneX[6] { 0.06f, 0.17f, 0.30f, 0.42f, 0.905f, 0.95f };
        const float stoneH[6] { 0.085f, 0.070f, 0.090f, 0.075f, 0.110f, 0.078f };
        for (int i = 0; i < 6; ++i)
        {
            const float sw = h * 0.036f, sh = h * stoneH[i], sx = w * stoneX[i];
            juce::Path stone;
            stone.startNewSubPath (sx, inkGround + 4.0f);
            stone.lineTo (sx, inkGround - sh + sw * 0.5f);
            stone.quadraticTo (sx, inkGround - sh, sx + sw * 0.5f, inkGround - sh);
            stone.quadraticTo (sx + sw, inkGround - sh, sx + sw, inkGround - sh + sw * 0.5f);
            stone.lineTo (sx + sw, inkGround + 4.0f);
            g.setColour (pencil.withAlpha (0.45f));
            g.strokePath (stone, juce::PathStrokeType (1.0f));
        }

        const float hx = w * 0.470f, hw = w * 0.075f, hh = h * 0.105f, hy = inkGround + 4.0f - hh;
        juce::Path houseLine;
        houseLine.startNewSubPath (hx, inkGround + 4.0f);
        houseLine.lineTo (hx, hy);
        houseLine.lineTo (hx + hw * 0.5f, hy - hh * 0.55f);
        houseLine.lineTo (hx + hw, hy);
        houseLine.lineTo (hx + hw, inkGround + 4.0f);
        g.strokePath (houseLine, juce::PathStrokeType (1.0f));
        drawPanelChrome (g);
        return;
    }

    // ---- Graveyard at night (drawn once per size; never repainted per frame) ----
    juce::ColourGradient sky (C (sc.skyTop), 0.0f, 0.0f,
                              C (sc.skyBottom), 0.0f, h * 0.90f, false);
    sky.addColour (0.55, C (sc.skyMid));
    g.setGradientFill (sky);
    g.fillAll();

    // Sickly green mist glowing up from the horizon.
    g.setGradientFill (juce::ColourGradient (C (sc.glow).withAlpha (0.0f), 0.0f, h * 0.50f,
                                             C (sc.glow).withAlpha (sc.glowAlpha), 0.0f, h * 0.90f, false));
    g.fillRect (0.0f, h * 0.50f, w, h * 0.50f);

    juce::Random random (91);
    for (int i = 0; sc.stars && i < 120; ++i)
    {
        const float px = random.nextFloat() * w;
        const float py = random.nextFloat() * h * 0.62f;
        const float size = 0.8f + random.nextFloat() * 1.3f;
        g.setColour (juce::Colours::white.withAlpha (0.10f + random.nextFloat() * 0.45f));
        g.fillEllipse (px, py, size, size);
    }

    // Layered distant hills and a ruined cemetery fence. Static cached geometry, not animated.
    for (int layer = 0; layer < 2; ++layer)
    {
        const float baseline = h * (0.68f + (float) layer * 0.09f);
        juce::Path ridge;
        ridge.startNewSubPath (0.0f, baseline);
        float lastY = baseline;
        for (int n = 1; n <= 12; ++n)
        {
            const float px = w * (float) n / 12.0f;
            const float py = baseline - h * (0.035f + 0.075f * random.nextFloat());
            const float midX = px - w / 24.0f;
            ridge.cubicTo (midX, lastY, midX, py, px, py);
            lastY = py;
        }
        ridge.lineTo (w, h); ridge.lineTo (0.0f, h); ridge.closeSubPath();
        const auto distant = C (sc.skyMid).interpolatedWith (C (sc.mist), 0.14f);
        const auto near = C (sc.skyTop).interpolatedWith (juce::Colour (0xff080b0d), 0.35f);
        g.setGradientFill (juce::ColourGradient ((layer == 0 ? distant : near).withAlpha (0.84f),
                                                 0.0f, baseline - h * 0.10f,
                                                 near.withAlpha (0.96f), 0.0f, h, false));
        g.fillPath (ridge);
    }
    for (int cloud = 0; cloud < 10; ++cloud)
    {
        const float x = w * random.nextFloat(), y = h * (0.12f + 0.48f * random.nextFloat());
        const float rw = w * (0.07f + 0.15f * random.nextFloat()), rh = h * 0.028f;
        g.setGradientFill (juce::ColourGradient (C (sc.mist).withAlpha (0.045f), x, y,
                                                C (sc.mist).withAlpha (0.0f), x, y + rh, true));
        g.fillEllipse (x - rw, y - rh, rw * 2.0f, rh * 2.0f);
    }
    // Broad atmospheric separation behind the foreground; cached once, not animated.
    const float horizonY = h * 0.69f;
    juce::ColourGradient horizon (C (sc.mist).withAlpha (0.0f), 0.0f, horizonY - h * 0.095f,
                                   C (sc.mist).withAlpha (0.0f), 0.0f, horizonY + h * 0.10f, false);
    horizon.addColour (0.48, C (sc.mist).withAlpha (0.115f));
    g.setGradientFill (horizon);
    g.fillRect (0.0f, horizonY - h * 0.095f, w, h * 0.195f);
    // Distant tree silhouettes on the cemetery ridge, below the main controls.
    // A separate seed keeps the established foreground geometry deterministic.
    juce::Random woods (197);
    for (int tree = 0; tree < 48; ++tree)
    {
        const float tx = w * ((float) tree + 0.35f + 0.3f * woods.nextFloat()) / 48.0f;
        const float ty = h * (0.735f + 0.025f * std::sin (tx / w * 12.0f));
        const float th = h * (0.035f + 0.065f * woods.nextFloat());
        const float tw = th * (0.21f + 0.12f * woods.nextFloat());
        g.setColour (C (sc.skyTop).interpolatedWith (juce::Colour (0xff080b0d), 0.45f).withAlpha (0.72f));
        for (int tier = 0; tier < 3; ++tier)
        {
            const float t = (float) tier;
            juce::Path crown;
            crown.addTriangle (tx, ty - th + t * th * 0.20f,
                               tx - tw * (0.58f + 0.21f * t), ty - th * (0.54f - 0.22f * t),
                               tx + tw * (0.58f + 0.21f * t), ty - th * (0.54f - 0.22f * t));
            g.fillPath (crown);
        }
        g.fillRect (tx - 0.65f, ty - th * 0.17f, 1.3f, th * 0.17f);
    }
    const float fenceY = h * 0.825f;
    g.setColour (juce::Colour (0xff0a0d10).withAlpha (0.70f));
    for (int i = 0; i < 35; ++i)
    {
        const float x = w * (float) i / 34.0f;
        const float post = h * (0.043f + 0.014f * random.nextFloat());
        g.fillRect (x - 1.2f, fenceY - post, 2.4f, post + h * 0.07f);
        juce::Path point;
        point.addTriangle (x - 3.0f, fenceY - post + 1.0f, x, fenceY - post - 5.0f, x + 3.0f, fenceY - post + 1.0f);
        g.fillPath (point);
    }
    g.drawLine (0.0f, fenceY + 3.0f, w, fenceY + 3.0f, 2.0f);
    g.drawLine (0.0f, fenceY + h * 0.045f, w, fenceY + h * 0.045f, 1.5f);

    // Moon with a soft halo, between the dial and the skeleton.
    const float moonX = w * 0.558f;
    const float moonY = h * 0.17f;
    const float moonR = h * 0.072f;
    g.setGradientFill (juce::ColourGradient (C (sc.moonHalo).withAlpha (0.22f), moonX, moonY,
                                             C (sc.moonHalo).withAlpha (0.0f), moonX + moonR * 2.7f, moonY, true));
    g.fillEllipse (moonX - moonR * 2.7f, moonY - moonR * 2.7f, moonR * 5.4f, moonR * 5.4f);
    juce::ColourGradient corona (C (sc.moonHalo).withAlpha (0.38f), moonX, moonY,
                                C (sc.moonHalo).withAlpha (0.0f), moonX + moonR * 1.8f, moonY, true);
    corona.addColour (0.55, C (sc.moonHalo).withAlpha (0.21f));
    corona.addColour (0.76, C (sc.moonHalo).withAlpha (0.065f));
    g.setGradientFill (corona);
    g.fillEllipse (moonX - moonR * 1.8f, moonY - moonR * 1.8f, moonR * 3.6f, moonR * 3.6f);
    drawLunarSurface (g, moonX, moonY, moonR, scale, C (sc.moonLight).brighter (0.16f),
                      C (sc.moonDark).darker (0.32f));
    g.setColour (C (sc.moonLight).withAlpha (0.40f));
    g.drawEllipse (moonX - moonR + 0.5f, moonY - moonR + 0.5f, moonR * 2.0f - 1.0f, moonR * 2.0f - 1.0f, 0.8f);

    const float baseGround = h * 0.91f;

    // Faint ghosts drifting in the dark.
    const auto drawGhost = [&g] (float gx, float gy, float gs, float alpha)
    {
        juce::Path ghost;
        ghost.startNewSubPath (gx - gs * 0.5f, gy + gs * 0.9f);
        ghost.lineTo (gx - gs * 0.5f, gy);
        ghost.quadraticTo (gx - gs * 0.5f, gy - gs * 0.62f, gx, gy - gs * 0.62f);
        ghost.quadraticTo (gx + gs * 0.5f, gy - gs * 0.62f, gx + gs * 0.5f, gy);
        ghost.lineTo (gx + gs * 0.5f, gy + gs * 0.9f);
        ghost.quadraticTo (gx + gs * 0.33f, gy + gs * 0.72f, gx + gs * 0.17f, gy + gs * 0.9f);
        ghost.quadraticTo (gx, gy + gs * 0.72f, gx - gs * 0.17f, gy + gs * 0.9f);
        ghost.quadraticTo (gx - gs * 0.33f, gy + gs * 0.72f, gx - gs * 0.5f, gy + gs * 0.9f);
        ghost.closeSubPath();
        juce::ColourGradient ghostShade (juce::Colour (0xffdbe8ef).withAlpha (alpha * 1.30f),
                                          gx - gs * 0.35f, gy - gs * 0.55f,
                                          juce::Colour (0xff9bacc3).withAlpha (alpha * 0.55f),
                                          gx + gs * 0.5f, gy + gs * 0.9f, false);
        g.setGradientFill (ghostShade);
        g.fillPath (ghost);
        g.setColour (juce::Colour (0xff05070b).withAlpha (juce::jmin (1.0f, alpha * 4.0f)));
        g.fillEllipse (gx - gs * 0.22f, gy - gs * 0.16f, gs * 0.12f, gs * 0.17f);
        g.fillEllipse (gx + gs * 0.10f, gy - gs * 0.16f, gs * 0.12f, gs * 0.17f);
        g.fillEllipse (gx - gs * 0.07f, gy + gs * 0.10f, gs * 0.14f, gs * 0.20f);
    };
    drawGhost (w * 0.225f, h * 0.30f, h * 0.075f, 0.13f);
    drawGhost (w * 0.135f, h * 0.52f, h * 0.055f, 0.10f);

    // Haunted house on the rise between the cassette and the skeleton.
    {
        const float hx = w * 0.470f;
        const float hw = w * 0.075f;
        const float hh = h * 0.105f;
        const float hy = baseGround + 4.0f - hh;
        const float towerW = w * 0.022f;
        const float towerH = h * 0.175f;
        const float towerX = hx + hw - towerW * 0.4f;
        const float towerY = baseGround + 4.0f - towerH;
        const juce::Colour silhouette (0xff04060a);
        g.setColour (silhouette);
        g.fillRect (hx, hy, hw, hh);
        juce::Path roof;
        roof.startNewSubPath (hx - hw * 0.06f, hy);
        roof.lineTo (hx + hw * 0.5f, hy - hh * 0.55f);
        roof.lineTo (hx + hw * 1.06f, hy);
        roof.closeSubPath();
        g.fillPath (roof);
        g.fillRect (towerX, towerY, towerW, towerH);
        juce::Path spire;
        spire.startNewSubPath (towerX - towerW * 0.18f, towerY);
        spire.lineTo (towerX + towerW * 0.5f, towerY - towerH * 0.30f);
        spire.lineTo (towerX + towerW * 1.18f, towerY);
        spire.closeSubPath();
        g.fillPath (spire);
        // Roof flashing, plank siding and weathered stone, visible in every scene.
        g.setColour (C (sc.mist).withAlpha (0.27f));
        g.strokePath (roof, juce::PathStrokeType (0.8f));
        g.strokePath (spire, juce::PathStrokeType (0.8f));
        for (int plank = 1; plank < 8; ++plank)
        {
            const float y = hy + hh * (float) plank / 8.0f;
            g.drawLine (hx + 1.0f, y, hx + hw - 1.0f, y, 0.6f);
        }
        for (int brick = 1; brick < 10; ++brick)
        {
            const float y = towerY + towerH * (float) brick / 10.0f;
            g.drawLine (towerX + 1.0f, y, towerX + towerW - 1.0f, y, 0.6f);
        }
        g.setColour (juce::Colour (0xff030405));
        g.fillRoundedRectangle (hx + hw * 0.40f, hy + hh * 0.59f, hw * 0.21f, hh * 0.41f, 1.5f);

        const auto glowWindow = [&g, &C, &sc] (float wx, float wy, float ww, float wh)
        {
            if (sc.windowAlpha <= 0.0f)
                return;
            g.setGradientFill (juce::ColourGradient (C (sc.windowCore).withAlpha (0.30f * sc.windowAlpha), wx + ww * 0.5f, wy + wh * 0.5f,
                                                     C (sc.windowCore).withAlpha (0.0f), wx + ww * 0.5f + ww * 2.6f, wy + wh * 0.5f, true));
            g.fillEllipse (wx - ww * 2.1f, wy - wh * 1.6f, ww * 5.2f, wh * 4.2f);
            g.setColour (C (sc.windowCore).brighter (0.35f).withAlpha (0.92f * sc.windowAlpha));
            g.fillRect (wx, wy, ww, wh);
            g.setColour (juce::Colour (0xff1d1716).withAlpha (0.70f));
            g.drawLine (wx + ww * 0.5f, wy, wx + ww * 0.5f, wy + wh, 0.8f);
            g.drawLine (wx, wy + wh * 0.5f, wx + ww, wy + wh * 0.5f, 0.8f);
        };
        glowWindow (hx + hw * 0.18f, hy + hh * 0.25f, hw * 0.16f, hh * 0.26f);
        glowWindow (hx + hw * 0.62f, hy + hh * 0.25f, hw * 0.16f, hh * 0.26f);
        glowWindow (towerX + towerW * 0.30f, towerY + towerH * 0.16f, towerW * 0.40f, towerH * 0.12f);
    }

    // Twisted dead trees framing the scene.
    const auto branch = [&g, &random, &C, &sc] (auto&& self, float bx, float by, float angle,
                                       float len, float thick, int depth) -> void
    {
        const float ex = bx + std::sin (angle) * len;
        const float ey = by - std::cos (angle) * len;
        g.setColour (juce::Colour (0xff05070a));
        g.drawLine (bx, by, ex, ey, thick);
        if (thick > 2.2f)
        {
            const float nx = std::cos (angle) * thick * 0.33f;
            const float ny = std::sin (angle) * thick * 0.33f;
            g.setColour (C (sc.mist).withAlpha (0.15f));
            g.drawLine (bx + nx, by + ny, ex + nx * 0.72f, ey + ny * 0.72f, 0.75f);
        }
        if (depth <= 0 || len < 6.0f)
            return;
        const int children = depth > 2 ? 2 : (random.nextBool() ? 2 : 1);
        for (int c = 0; c < children; ++c)
        {
            const float spread = (c == 0 ? -1.0f : 1.0f) * (0.35f + random.nextFloat() * 0.55f);
            self (self, ex, ey, angle + spread, len * (0.62f + random.nextFloat() * 0.18f),
                  thick * 0.66f, depth - 1);
        }
    };
    branch (branch, w * 0.020f, baseGround + 8.0f, 0.10f, h * 0.20f, 7.0f, 6);
    branch (branch, w * 0.985f, baseGround + 8.0f, -0.12f, h * 0.17f, 6.0f, 6);

    // Tombstones and crosses, then the ground so their bases sink into it.
    struct Stone { float x, width, height; int kind; };
    const Stone stones[] = {
        { 0.060f, 0.040f, 0.085f, 0 }, { 0.170f, 0.030f, 0.070f, 1 }, { 0.300f, 0.042f, 0.090f, 0 },
        { 0.420f, 0.034f, 0.075f, 2 }, { 0.590f, 0.034f, 0.074f, 1 },
        { 0.905f, 0.040f, 0.110f, 0 }, { 0.948f, 0.030f, 0.078f, 2 }, { 0.975f, 0.026f, 0.066f, 1 }
    };
    const float groundY = h * 0.91f;
    for (const auto& stone : stones)
    {
        const float sx = w * stone.x;
        const float sw = h * stone.width;
        const float sh = h * stone.height;
        const float top = groundY - sh;
        juce::Path shape;
        if (stone.kind == 0)        // arched headstone
        {
            shape.addRectangle (sx, top + sw * 0.5f, sw, sh - sw * 0.5f + 6.0f);
            shape.addEllipse (sx, top, sw, sw);
        }
        else if (stone.kind == 1)   // cross
        {
            shape.addRectangle (sx + sw * 0.38f, top, sw * 0.24f, sh + 6.0f);
            shape.addRectangle (sx, top + sh * 0.22f, sw, sw * 0.22f);
        }
        else                        // plain slab with a chipped corner
        {
            shape.startNewSubPath (sx, top + sw * 0.35f);
            shape.lineTo (sx + sw * 0.4f, top);
            shape.lineTo (sx + sw, top);
            shape.lineTo (sx + sw, groundY + 6.0f);
            shape.lineTo (sx, groundY + 6.0f);
            shape.closeSubPath();
        }
        g.setGradientFill (juce::ColourGradient (C (sc.mist).interpolatedWith (juce::Colour (0xff14171a), 0.78f), sx, top,
                                                juce::Colour (0xff080a0d), sx + sw, groundY, false));
        g.fillPath (shape);
        g.setColour (C (sc.mist).withAlpha (0.30f));
        g.strokePath (shape, juce::PathStrokeType (0.8f));
        if (stone.kind != 1)
        {
            g.setColour (C (sc.mist).withAlpha (0.27f));
            g.setFont (juce::Font (juce::FontOptions (juce::jlimit (5.0f, 9.0f, sw * 0.34f), juce::Font::bold)));
            g.drawText ("RIP", juce::roundToInt (sx), juce::roundToInt (top + sh * 0.28f), juce::roundToInt (sw), 11, juce::Justification::centred);
            for (int n = 0; n < 3; ++n)
                g.drawLine (sx + sw * 0.25f, top + sh * (0.56f + 0.08f * (float) n), sx + sw * 0.75f, top + sh * (0.56f + 0.08f * (float) n), 0.65f);
        }
    }

    juce::Path ground;
    ground.startNewSubPath (0.0f, h * 0.925f);
    ground.cubicTo (w * 0.28f, h * 0.885f, w * 0.60f, h * 0.945f, w, h * 0.90f);
    ground.lineTo (w, h);
    ground.lineTo (0.0f, h);
    ground.closeSubPath();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0a0d10), 0.0f, h * 0.88f,
                                             juce::Colour (0xff040506), 0.0f, h, false));
    g.fillPath (ground);

    // Drifting ground fog.
    for (int band = 0; band < 3; ++band)
    {
        const float fy = h * (0.70f + 0.095f * (float) band);
        const float fh = h * 0.15f;
        juce::ColourGradient fog (C (sc.mist).withAlpha (0.0f), 0.0f, fy - fh * 0.5f,
                                  C (sc.mist).withAlpha (0.0f), 0.0f, fy + fh * 0.5f, false);
        fog.addColour (0.5, C (sc.mist).withAlpha (0.075f));
        g.setGradientFill (fog);
        g.fillRect (0.0f, fy - fh * 0.5f, w, fh);
    }

    // Cobweb in the top-left corner.
    {
        const float webCx = 16.0f, webCy = 16.0f, webR = h * 0.17f;
        const float quarter = juce::MathConstants<float>::halfPi;
        g.setColour (juce::Colour (0xffd9e4f0).withAlpha (0.46f));
        for (int spoke = 0; spoke <= 6; ++spoke)
        {
            const float a = (float) spoke * quarter / 6.0f;
            g.drawLine (webCx, webCy, webCx + std::cos (a) * webR, webCy + std::sin (a) * webR, 1.05f);
        }
        for (int ring = 1; ring <= 4; ++ring)
        {
            const float r = webR * (float) ring / 4.5f;
            juce::Path strand;
            for (int spoke = 0; spoke <= 6; ++spoke)
            {
                const float a = (float) spoke * quarter / 6.0f;
                const float px = webCx + std::cos (a) * r;
                const float py = webCy + std::sin (a) * r;
                if (spoke == 0)
                    strand.startNewSubPath (px, py);
                else
                {
                    const float am = a - quarter / 12.0f;
                    strand.quadraticTo (webCx + std::cos (am) * r * 0.90f, webCy + std::sin (am) * r * 0.90f, px, py);
                }
            }
            g.strokePath (strand, juce::PathStrokeType (1.0f));
        }
    }

    // Something watching from the dark.
    {
        const float ex = w * 0.085f, ey = h * 0.30f, gap = h * 0.028f;
        for (int eye = -1; eye <= 1; eye += 2)
        {
            const float px = ex + (float) eye * gap;
            g.setGradientFill (juce::ColourGradient (C (sc.windowCore).withAlpha (0.35f), px, ey,
                                                     C (sc.windowCore).withAlpha (0.0f), px + h * 0.030f, ey, true));
            g.fillEllipse (px - h * 0.030f, ey - h * 0.030f, h * 0.060f, h * 0.060f);
            g.setColour (C (sc.windowCore).brighter (0.5f));
            g.fillEllipse (px - h * 0.008f, ey - h * 0.005f, h * 0.016f, h * 0.011f);
        }
    }

    // Fine grass and ground highlights, baked with the environment.
    for (int i = 0; i < 140; ++i)
    {
        const float gx = random.nextFloat() * w;
        const float gy = h * (0.917f + 0.052f * random.nextFloat());
        const float height = 2.0f + h * 0.016f * random.nextFloat();
        g.setColour (C (sc.mist).withAlpha (0.055f + 0.06f * random.nextFloat()));
        g.drawLine (gx, gy, gx + (random.nextFloat() - 0.5f) * height, gy - height, 0.7f);
    }
    // Vignette, then a little deterministic grain.
    g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, w * 0.5f, h * 0.45f,
                                             juce::Colours::black.withAlpha (0.55f), 0.0f, 0.0f, true));
    g.fillAll();
    for (int i = 0; i < 360; ++i)
    {
        const float px = random.nextFloat() * w;
        const float py = random.nextFloat() * h;
        const float alpha = random.nextFloat() * 0.020f;
        g.setColour ((i % 3 == 0 ? juce::Colours::white : juce::Colours::black).withAlpha (alpha));
        g.fillEllipse (px, py, 1.0f, 1.0f);
    }
    drawFog (g);
    drawPanelChrome (g);
}

juce::Rectangle<int> EndlessSmileInspiredAudioProcessorEditor::getCharacterBounds() const
{
    // Everything the animated character can touch lies right of this line, clear of
    // the dial and cassette, so animation never forces those controls to repaint.
    const int x = juce::roundToInt ((float) getWidth() * 0.46f);
    return { x, 0, getWidth() - x, getHeight() };
}

void EndlessSmileInspiredAudioProcessorEditor::timerCallback()
{
    // 30 Hz housekeeping; JUCE repaints the dial directly on value changes.
    // Decorative work is rate-limited and suspended when the editor is hidden.
    //
    // Every animation step below is scaled by the real time since the previous tick, so motion
    // stays even when the OS delivers timer ticks unevenly (1.0 = one tick of an ideal 60 Hz).
    if (! isShowing())
    {
        lastTickMs = 0.0;
        return;
    }
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const float tickScale = lastTickMs > 0.0 ? juce::jlimit (0.25f, 4.0f, (float) (nowMs - lastTickMs) * 0.06f) : 1.0f;
    lastTickMs = nowMs;
    const auto follow = [tickScale] (float perTick) { return 1.0f - std::pow (1.0f - perTick, tickScale); };
    const auto decay = [tickScale] (float perTick) { return std::pow (perTick, tickScale); };

    const float tabTarget = (float) (juce::jmax (1, preset.getSelectedId()) - 1) / (float) (numPresets - 1);
    const bool tabSliding = ! juce::approximatelyEqual (tabSlide, tabTarget);
    if (tabSliding)
    {
        tabSlide += (tabTarget - tabSlide) * follow (0.18f);
        if (std::abs (tabTarget - tabSlide) < 0.0015f)
            tabSlide = tabTarget;
        lookAndFeel.setCassetteTabPosition (tabSlide);
        preset.repaint();
    }

    const bool intensityActive = intensity.isMouseOver (true) || intensity.isMouseButtonDown();
    const bool corruptionActive = corruption.isMouseOver (true) || corruption.isMouseButtonDown();
    if (intensityActive != intensityHover)
    {
        intensityHover = intensityActive;
        intensity.repaint();
    }
    if (corruptionActive != corruptionHover)
    {
        corruptionHover = corruptionActive;
        corruption.repaint();
    }
    const bool busy = tabSliding || settingsOpen || intensity.isMouseButtonDown() || corruption.isMouseButtonDown();

    // Tempo awareness: lock to the host's beat while it plays, otherwise free-run at its tempo.
    const float bpm = owner.hostBpmValid.load() ? owner.hostBpm.load() : 100.0f;
    const float ppq = owner.hostPpq.load();
    if (owner.hostPlaying.load() && ppq >= 0.0f)
        beatPhase = ppq - std::floor (ppq);
    else
        beatPhase += bpm / 60.0f / 60.0f * tickScale;
    beatPhase -= std::floor (beatPhase);
    if (! busy && ! liteMode && owner.hostPlaying.load() && (animationFrame % 3) == 0)
        repaint (getBatBounds());

    // Reactive expression: a sudden jump in the input level startles the skeleton.
    const float level = owner.inputLevel.load();
    levelSlow += (level - levelSlow) * follow (0.03f);
    const float startleTarget = juce::jlimit (0.0f, 1.0f, (level - levelSlow * 1.25f) * 5.0f);
    startle = juce::jmax (startleTarget, startle * decay (0.90f));
    if (startle < 0.01f)
        startle = 0.0f;

    // Atmospheric fog is baked into the scene cache. Decorative motion is confined to
    // the bat/mascot regions so it never forces full-width hardware repaints.
    paintPeakMs *= 0.97f;

    const float previousIntensity = animatedIntensity;
    const float previousBlink = blinkAmount;
    // The skeleton eases toward the knob (about 90 ms), so its pose flows instead of stepping
    // with every mouse movement; the dial and the number stay exact.
    const float poseTarget = juce::jlimit (0.0f, 1.0f, (float) intensity.getValue() / 110.0f);
    animatedIntensity += (poseTarget - animatedIntensity) * follow (0.16f);
    if (std::abs (poseTarget - animatedIntensity) < 0.0005f)
        animatedIntensity = poseTarget;
    if (! juce::approximatelyEqual (animatedIntensity, previousIntensity))
        characterDirty = true;

    // Idle motion and blinking keep their original pace (tuned at 30 Hz, so half-steps here).
    animationPhase += (0.035f + 0.055f * animatedIntensity) * 0.5f * tickScale;
    if (animationPhase >= juce::MathConstants<float>::twoPi)
        animationPhase -= juce::MathConstants<float>::twoPi;

    ++animationFrame;
    if (framesUntilBlink <= 0)
    {
        blinkAmount = 1.0f;
        framesUntilBlink = 92 + (animationFrame % 61);
    }
    else
    {
        blinkAmount *= decay (0.742f);
        if (blinkAmount < 0.005f)
            blinkAmount = 0.0f;
        --framesUntilBlink;
    }

    // Adaptive refresh: smooth 30 Hz when affordable, throttle only the mascot when
    // measured native raster cost rises. In LITE, parameter-driven poses only.
    const int cadence = (mascotRenderMs > 9.0 || paintPeakMs > 15.0f) ? (busy ? 3 : 2) : 1;
    const bool signalMoving = owner.hostPlaying.load() || level > 0.001f;
    const bool animating = (signalMoving && animatedIntensity > 0.002f) || blinkAmount > 0.0f || previousBlink > 0.0f;
    const bool ambient = ! liteMode && ! busy && (animating || startle > 0.0f);
    if ((characterDirty || ambient) && (animationFrame % cadence) == 0)
    {
        characterDirty = false;
        mascotNeedsRender = true;
        repaint (getCharacterBounds());
    }
}
