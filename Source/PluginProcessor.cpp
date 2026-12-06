#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Presets 0-6 are the original seven; 7-15 are the nine graveyard presets.
    constexpr int presetCount = 16;

    // Length of one rise in the Hard presets (Smack You in the Face, Broken Teeth).
    // Placeholder pending a decision: a fixed time in seconds, or tempo-synced.
    constexpr float hardRiserLoopSeconds = 8.0f;

    // The reverb is fed through its own high-pass that stops rising at this frequency, so in the
    // full-sweep presets the dry signal can thin out to air while a reverb wash remains at the top.
    constexpr float washMaxCutoff = 2500.0f;

    // Transparent below 0.9, then rolls off smoothly so the effect never exceeds 1.0.
    inline float softCeiling (float x) noexcept
    {
        const float a = std::abs (x);
        if (a <= 0.9f)
            return x;
        return std::copysign (0.9f + 0.1f * std::tanh ((a - 0.9f) / 0.1f), x);
    }
}

EndlessSmileInspiredAudioProcessor::EndlessSmileInspiredAudioProcessor()
    : AudioProcessor (BusesProperties().withInput  ("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "PARAMETERS", createParameters())
{
    intensityParameter = state.getRawParameterValue ("intensity");
    presetParameter = state.getRawParameterValue ("preset");
    mixParameter = state.getRawParameterValue ("mix");
    syncParameter = state.getRawParameterValue ("sync");
    corruptionParameter = state.getRawParameterValue ("corruption");
}

juce::AudioProcessorValueTreeState::ParameterLayout EndlessSmileInspiredAudioProcessor::createParameters()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> parameters;
    parameters.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "intensity", 1 }, "Intensity", NormalisableRange<float> (0.0f, 110.0f, 0.01f), 0.0f));
    parameters.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "preset", 1 }, "Preset",
        StringArray { "Fist in the Air", "Helium Jumping", "No Limit", "Face Melting Joy",
                     "Smack You in the Face", "Broken Teeth", "Dada Dynamite",
                     "Midnight Howl", "Banshee Scream", "Ghost Whisper",
                     "Rattling Bones", "Crypt Drone",
                     "Wailing Wraith", "Zombie Groan", "Coffin Creak", "Haunted Bells" }, 0));
    parameters.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "mix", 1 }, "Mix", NormalisableRange<float> (0.0f, 1.0f, 0.001f), 1.0f));
    parameters.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "sync", 1 }, "Tempo Sync", true));
    parameters.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "corruption", 1 }, "Corruption", NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.0f));
    return { parameters.begin(), parameters.end() };
}

void EndlessSmileInspiredAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (samplesPerBlock);
    currentSampleRate = sampleRate;
    activePreset = juce::jlimit (0, presetCount - 1, juce::roundToInt (presetParameter->load()));
    pendingPreset = activePreset;
    presetFade = 1.0f;
    presetTransition = 0;
    constexpr float transitionSeconds = 0.008f; // 8ms down + 8ms up
    presetFadeStep = 1.0f / juce::jmax (1.0f, (float) (sampleRate * transitionSeconds));

    reverb.setSampleRate (sampleRate);

    juce::Reverb::Parameters reverbParameters;
    reverbParameters.roomSize = 0.78f;
    reverbParameters.damping = 0.28f;
    reverbParameters.wetLevel = 0.0f; // updated smoothly per block from intensity
    reverbParameters.dryLevel = 0.0f; // wet-only: the dry path is summed explicitly at unity gain
    reverbParameters.width = 1.0f;
    reverb.setParameters (reverbParameters);
    reverb.reset();

    juce::dsp::ProcessSpec monoSpec { sampleRate, (juce::uint32) juce::jmax (1, getBlockSize()), 1 };
    for (auto* filters : { &highPassFilters, &washFilters })
        for (auto& filter : *filters)
        {
            filter.reset();
            filter.prepare (monoSpec);
            filter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
            filter.setCutoffFrequency (20.0f);
            filter.setResonance (0.707f);
        }

    for (auto& delay : delayLines)
    {
        delay.setMaximumDelayInSamples (juce::jmax (2, (int) std::ceil (sampleRate * 1.25)));
        delay.prepare (monoSpec);
        delay.reset();
        delay.setDelay ((float) (sampleRate * 0.22));
    }

    for (auto& filter : scaryBandFilters)
    {
        filter.prepare (sampleRate);
        filter.setCutoffFrequency (800.0f);
        filter.setResonance (5.0f);
    }
    lfoPhaseA = lfoPhaseB = lfoPhaseC = lfoPhaseD = 0.0f;
    vibratoPhase = scarePhase = scarePhase2 = roughPhase = 0.0f;
    for (int k = 0; k < 4; ++k)
        bellPhase[k] = bellEnv[k] = 0.0f;
    bellFreq = 196.0f;
    clickEnv[0] = clickEnv[1] = 0.0f;
    feedbackDamp[0] = feedbackDamp[1] = 0.0f;

    smoothedIntensity.reset (sampleRate, 0.025);
    smoothedMix.reset (sampleRate, 0.02);
    smoothedCorruption.reset (sampleRate, 0.05);
    levelEnv = 0.0f;
    // Slow glide on delay time so moving the knob never clicks or zippers the echo.
    smoothedDelaySeconds.reset (sampleRate, 0.30);
    smoothedIntensity.setCurrentAndTargetValue (intensityParameter->load());
    smoothedMix.setCurrentAndTargetValue (mixParameter->load());
    smoothedCorruption.setCurrentAndTargetValue (corruptionParameter->load());
    smoothedDelaySeconds.setCurrentAndTargetValue (0.12f + 0.20f * (intensityParameter->load() / 110.0f));
    hostBpmValid.store (false);
    hostPlaying.store (false);
    hostPpq.store (-1.0f);
    noiseState = 0x12345678u;
    noiseStateRight = 0x9e3779b9u;
    riserPhase = 0.0f;
    riserRamp = 0.0f;
}

void EndlessSmileInspiredAudioProcessor::releaseResources() {}

bool EndlessSmileInspiredAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    return layouts.getMainInputChannelSet() == output
        && (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo());
}

void EndlessSmileInspiredAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ignoreUnused (midi);
    juce::ScopedNoDenormals noDenormals;

    const int channels = juce::jmin (2, buffer.getNumChannels());
    const int samples = buffer.getNumSamples();
    if (channels == 0 || samples == 0)
        return;

    for (int channel = getTotalNumInputChannels(); channel < getTotalNumOutputChannels(); ++channel)
        buffer.clear (channel, 0, samples);

    pendingPreset = juce::jlimit (0, presetCount - 1, juce::roundToInt (presetParameter->load()));
    // Switch algorithms only at a block boundary when the wet path is silent.
    if (presetTransition == 1 && presetFade <= 0.0f)
    {
        activePreset = pendingPreset;
        presetTransition = 2;
    }
    if (presetTransition != 1 && pendingPreset != activePreset)
        presetTransition = 1;
    const int mode = activePreset;
    const bool graveyard = (mode >= 7);
    const bool hasDelay = (mode == 1 || mode == 3 || mode == 5 || mode == 6 || mode == 8 || mode == 9 || mode == 12);
    const bool hasNoiseAndRiser = (mode >= 4 && mode <= 6);
    const bool softHighPass = (mode <= 1);
    const float feedbackBase = (mode == 9) ? 0.42f : (mode == 12 ? 0.35f : 0.0f);   // haunting echo tails

    // Host tempo: never keep a stale BPM/transport flag after the host stops reporting it.
    // Missing or invalid BPM must use the documented fixed-time delay/riser fallback.
    bool validHostTempo = false;
    bool playing = false;
    float ppqPosition = -1.0f;
    if (auto* hostPlayHead = getPlayHead())
    {
        if (auto position = hostPlayHead->getPosition())
        {
            const auto& info = *position;
            if (auto bpm = info.getBpm())
            {
                if (std::isfinite (*bpm) && *bpm > 0.0)
                {
                    hostBpm.store ((float) *bpm);
                    validHostTempo = true;
                }
            }
            playing = info.getIsPlaying();
            if (auto ppq = info.getPpqPosition())
                if (std::isfinite (*ppq))
                    ppqPosition = (float) *ppq;
        }
    }
    hostBpmValid.store (validHostTempo);
    hostPlaying.store (playing);
    hostPpq.store (ppqPosition);

    // Peak envelope of the incoming signal; the editor uses it for the mascot's expression.
    // The same pass zeroes any NaN/inf/absurd sample: one such value from a host would otherwise
    // stay in the filters and the reverb for good.
    {
        float blockPeak = 0.0f;
        for (int channel = 0; channel < channels; ++channel)
            for (int n = 0; n < samples; ++n)
            {
                float sample = buffer.getSample (channel, n);
                if (! (std::abs (sample) < 1.0e6f))   // false for NaN as well
                {
                    sample = 0.0f;
                    buffer.setSample (channel, n, sample);
                }
                blockPeak = juce::jmax (blockPeak, std::abs (sample));
            }
        levelEnv = juce::jmax (blockPeak, levelEnv * 0.92f);
        inputLevel.store (levelEnv);
    }

    const bool syncOn = syncParameter->load() > 0.5f && hostBpmValid.load();
    const float beatSeconds = 60.0f / juce::jlimit (30.0f, 300.0f, hostBpm.load());
    const float riserLoopSeconds = syncOn ? juce::jlimit (2.0f, 20.0f, 8.0f * beatSeconds)   // 2 bars
                                          : hardRiserLoopSeconds;

    const float intensityTarget = intensityParameter->load();
    smoothedIntensity.setTargetValue (intensityTarget);
    smoothedCorruption.setTargetValue (corruptionParameter->load());
    smoothedMix.setTargetValue (mixParameter->load());
    float delayTarget = mode == 9 ? 0.36f : (mode == 12 ? 0.31f
                        : (mode == 8 ? 0.27f : 0.12f + 0.20f * (intensityTarget / 110.0f)));
    if (syncOn)
    {
        // Delay length in beats: an eighth, a dotted eighth or a quarter depending on the preset.
        const float beats = (mode == 1 || mode == 3) ? 0.5f : ((mode == 6 || mode == 9) ? 1.0f : 0.75f);
        delayTarget = juce::jmin (1.2f, beats * beatSeconds);
    }
    smoothedDelaySeconds.setTargetValue (delayTarget);

    // Reverb is present in every mode. The effect amount follows the smoothed
    // intensity so reverb settings do not jump between blocks.
    const float knobBlock = juce::jlimit (0.0f, 1.0f, smoothedIntensity.getCurrentValue() / 110.0f);
    const float blockIntensity = juce::jlimit (0.0f, 1.0f, knobBlock + smoothedCorruption.getCurrentValue() * 0.45f * (1.0f - knobBlock));
    auto reverbParameters = reverb.getParameters();
    reverbParameters.roomSize = graveyard ? 0.84f + 0.14f * blockIntensity : 0.72f + 0.22f * blockIntensity;
    reverbParameters.damping = graveyard ? 0.45f : 0.30f;
    reverbParameters.wetLevel = graveyard ? 0.14f + 0.40f * blockIntensity : 0.08f + 0.42f * blockIntensity;
    reverbParameters.dryLevel = 0.0f; // wet-only; the dry signal is added back at unity below
    reverbParameters.width = 1.0f;
    reverb.setParameters (reverbParameters);

    const float sr = (float) currentSampleRate;
    const float twoPi = juce::MathConstants<float>::twoPi;
    const float lfoAStep = twoPi * 0.13f / sr;
    const float lfoBStep = twoPi * 0.37f / sr;
    const float lfoCStep = twoPi * 0.22f / sr;
    const float lfoDStep = twoPi * 0.33f / sr;
    const float vibratoStep = twoPi * 6.1f / sr;
    const float roughStep = twoPi * 17.0f / sr;
    const float bellDecay[4] { std::exp (-1.0f / (3.5f * sr)), std::exp (-1.0f / (2.2f * sr)),
                               std::exp (-1.0f / (1.4f * sr)), std::exp (-1.0f / (0.8f * sr)) };
    const float clickDecay = std::exp (-1.0f / (0.012f * sr));
    const float maxBandCentre = sr * 0.45f;
    const auto wrapPhase = [twoPi] (float& phase) noexcept { if (phase >= twoPi) phase -= twoPi; };

    if (graveyard)
    {
        const float bandQ = mode == 7 ? 10.0f : (mode == 8 ? 3.5f : (mode == 9 ? 5.0f : (mode == 10 ? 2.5f
                          : (mode == 12 ? 3.0f : (mode == 13 ? 4.0f : (mode == 14 ? 14.0f : 4.5f))))));
        for (auto& filter : scaryBandFilters)
        {
            filter.setResonance (bandQ);
            if (mode == 10)
                filter.setCutoffFrequency (3000.0f);
        }
    }

    const auto nextNoise = [] (uint32_t& st) noexcept
    {
        st ^= st << 13;
        st ^= st >> 17;
        st ^= st << 5;
        return ((float) (st & 0xffffu) / 32767.5f) - 1.0f;
    };

    const float maxCutoff = juce::jmin (softHighPass ? 200.0f : (graveyard ? 600.0f : 15000.0f), 0.45f * sr);
    float previousIntensity = -1.0f, previousWash = -1.0f, previousDelay = -1.0f;
    float previousDrive = -1.0f, makeup = 1.0f, voicePower = 0.0f, pitchPower = 0.0f;
    for (int i = 0; i < samples; ++i)
    {
        if (presetTransition == 1)
            presetFade = juce::jmax (0.0f, presetFade - presetFadeStep);
        else if (presetTransition == 2)
        {
            presetFade = juce::jmin (1.0f, presetFade + presetFadeStep);
            if (presetFade >= 1.0f)
                presetTransition = 0;
        }
        // Corruption pushes the whole effect up on its own (so it works as a one-knob macro
        // even with Intensity at zero), and adds drive, extra reverb and a little hiss below.
        const float corruption = smoothedCorruption.getNextValue();
        const float knobIntensity = juce::jlimit (0.0f, 110.0f, smoothedIntensity.getNextValue()) / 110.0f;
        const float intensity = juce::jlimit (0.0f, 1.0f, knobIntensity + corruption * 0.45f * (1.0f - knobIntensity));
        const float mix = juce::jlimit (0.0f, 1.0f, smoothedMix.getNextValue());
        // Never let the sweep reach Nyquist: at low sample rates 15 kHz would make the filter unstable.
        // Identical targets need no coefficient recalculation. During automation every
        // distinct smoothed value still updates at sample rate, preserving the sound.
        if (intensity < previousIntensity || intensity > previousIntensity)
        {
            const float cutoff = juce::jmap (std::pow (intensity, 1.35f), 20.0f, maxCutoff);
            for (auto& filter : highPassFilters)
                filter.setCutoffFrequency (cutoff);
            const float wash = juce::jmin (cutoff, washMaxCutoff);
            if (wash < previousWash || wash > previousWash)
            {
                for (auto& filter : washFilters)
                    filter.setCutoffFrequency (wash);
                previousWash = wash;
            }
            switch (mode)
            {
                case 7: voicePower = std::pow (intensity, 1.2f); break;
                case 8: pitchPower = std::pow (intensity, 1.4f); voicePower = std::pow (intensity, 1.1f); break;
                case 10: voicePower = std::pow (intensity, 0.8f); break;
                case 11: case 13: case 14: voicePower = std::pow (intensity, 0.9f); break;
                case 12: pitchPower = std::pow (intensity, 1.2f); break;
                default: break;
            }
            previousIntensity = intensity;
        }

        const float delaySamples = juce::jlimit (1.0f, (float) (currentSampleRate * 1.24),
                                                 smoothedDelaySeconds.getNextValue() * (float) currentSampleRate);
        if (delaySamples < previousDelay || delaySamples > previousDelay)
        {
            for (auto& delay : delayLines)
                delay.setDelay (delaySamples);
            previousDelay = delaySamples;
        }

        const float noiseLeft = nextNoise (noiseState);
        const float noiseRight = (channels == 2) ? nextNoise (noiseStateRight) : noiseLeft;

        // ---- Graveyard voices: synthesised layers that grow with intensity ----
        float layer[2] { 0.0f, 0.0f };
        if (graveyard)
        {
            const float sweepA = 0.5f + 0.5f * std::sin (lfoPhaseA);
            switch (mode)
            {
                case 7: // Midnight Howl: wind through a resonant band that drifts up and down
                {
                    const float gust = 0.55f + 0.45f * std::sin (lfoPhaseB);
                    const float centre = juce::jlimit (60.0f, maxBandCentre, 330.0f + (420.0f + 900.0f * intensity) * sweepA);
                    const float level = 0.78f * gust * voicePower;
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        scaryBandFilters[(size_t) channel].setCutoffFrequency (centre);
                        layer[channel] = scaryBandFilters[(size_t) channel].process (channel == 0 ? noiseLeft : noiseRight) * level;
                    }
                    break;
                }
                case 8: // Banshee Scream: rising, vibrato-laden voice through a vowel-like formant
                {
                    const float pitch = 520.0f + 1700.0f * pitchPower
                                      + 38.0f * std::sin (vibratoPhase) * (0.4f + intensity);
                    scarePhase += twoPi * pitch / sr;
                    wrapPhase (scarePhase);
                    const float osc = std::sin (scarePhase) + 0.55f * std::sin (2.0f * scarePhase)
                                    + 0.30f * std::sin (3.0f * scarePhase);
                    const float formant = juce::jlimit (60.0f, maxBandCentre, 1500.0f + 900.0f * intensity);
                    const float level = 0.037f * voicePower;
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        scaryBandFilters[(size_t) channel].setCutoffFrequency (formant);
                        const float voiced = scaryBandFilters[(size_t) channel].process (osc);
                        const float breath = (channel == 0 ? noiseLeft : noiseRight) * 0.075f;
                        layer[channel] = (std::tanh (voiced * 1.6f) + breath) * level;
                    }
                    break;
                }
                case 9: // Ghost Whisper: breathy, fluttering band of air (the echo does the haunting)
                {
                    const float centre = juce::jlimit (60.0f, maxBandCentre,
                                                       1800.0f + 2600.0f * (0.5f + 0.5f * std::sin (lfoPhaseC)));
                    const float trem = 0.5f + 0.5f * std::sin (lfoPhaseD);
                    const float level = 0.45f * trem * trem * intensity;
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        scaryBandFilters[(size_t) channel].setCutoffFrequency (centre);
                        layer[channel] = scaryBandFilters[(size_t) channel].process (channel == 0 ? noiseLeft : noiseRight) * level;
                    }
                    break;
                }
                case 10: // Rattling Bones: random dry clicks that get denser as intensity rises
                {
                    const float triggerChance = (3.0f + 55.0f * intensity * intensity) / sr;
                    const float level = 0.57f * voicePower;
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        const float own = channel == 0 ? noiseLeft : noiseRight;
                        const float other = channel == 0 ? noiseRight : noiseLeft;
                        if (0.5f * (own + 1.0f) < triggerChance)
                            clickEnv[channel] = 0.5f + 0.5f * std::abs (other);
                        const float click = other * clickEnv[channel];
                        clickEnv[channel] *= clickDecay;
                        layer[channel] = scaryBandFilters[(size_t) channel].process (click) * level;
                    }
                    break;
                }
                case 11: // Crypt Drone: two detuned low buzzes through a slowly moving vowel
                {
                    const float base = 46.0f * (1.0f + 0.012f * std::sin (lfoPhaseA));
                    scarePhase += twoPi * base / sr;
                    scarePhase2 += twoPi * base * 1.0113f / sr;
                    wrapPhase (scarePhase);
                    wrapPhase (scarePhase2);
                    const auto stack = [] (float ph) noexcept
                    {
                        return std::sin (ph) + 0.5f * std::sin (2.0f * ph)
                             + 0.33f * std::sin (3.0f * ph) + 0.25f * std::sin (4.0f * ph);
                    };
                    const float drone = 0.5f * (stack (scarePhase) + stack (scarePhase2));
                    const float centre = juce::jlimit (60.0f, maxBandCentre, 220.0f + 380.0f * sweepA);
                    const float level = 0.47f * voicePower;
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        scaryBandFilters[(size_t) channel].setCutoffFrequency (centre);
                        layer[channel] = scaryBandFilters[(size_t) channel].process (drone) * level;
                    }
                    break;
                }
                case 12: // Wailing Wraith: two slightly detuned, wavering voices through a drifting formant
                {
                    const float pitch = 300.0f + 650.0f * pitchPower
                                      + 55.0f * std::sin (vibratoPhase) * (0.5f + intensity);
                    scarePhase += twoPi * pitch / sr;
                    scarePhase2 += twoPi * pitch * 1.006f / sr;
                    wrapPhase (scarePhase);
                    wrapPhase (scarePhase2);
                    const float voice = std::sin (scarePhase) + 0.45f * std::sin (2.0f * scarePhase2)
                                      + 0.18f * std::sin (3.0f * scarePhase);
                    const float formant = juce::jlimit (60.0f, maxBandCentre, 700.0f + 700.0f * sweepA);
                    const float flutter = 0.65f + 0.35f * std::sin (lfoPhaseB);
                    const float level = 0.126f * flutter * intensity;
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        scaryBandFilters[(size_t) channel].setCutoffFrequency (formant);
                        layer[channel] = std::tanh (scaryBandFilters[(size_t) channel].process (voice) * 1.2f) * level;
                    }
                    break;
                }
                case 13: // Zombie Groan: a low, wobbling buzz with a growling amplitude and a moving vowel
                {
                    const float base = 62.0f + 22.0f * std::sin (lfoPhaseA) + 18.0f * intensity;
                    scarePhase += twoPi * base / sr;
                    wrapPhase (scarePhase);
                    float stack = 0.0f;
                    for (int k = 1; k <= 6; ++k)
                        stack += std::sin ((float) k * scarePhase) / (float) k;
                    const float rough = 0.55f + 0.45f * std::sin (roughPhase);
                    const float formant = juce::jlimit (60.0f, maxBandCentre,
                                                        380.0f + 420.0f * (0.5f + 0.5f * std::sin (lfoPhaseC)));
                    const float level = 0.139f * voicePower;
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        scaryBandFilters[(size_t) channel].setCutoffFrequency (formant);
                        layer[channel] = std::tanh (scaryBandFilters[(size_t) channel].process (stack) * rough * 2.2f) * level;
                    }
                    break;
                }
                case 14: // Coffin Creak: a very resonant band wandering up and down with a stick-slip wobble
                {
                    const float sweep = 0.6f * sweepA + 0.4f * (0.5f + 0.5f * std::sin (lfoPhaseC));
                    const float centre = juce::jlimit (60.0f, maxBandCentre,
                                                       420.0f + 1500.0f * sweep * (0.35f + 0.65f * intensity));
                    const float stick = 0.35f + 0.65f * std::pow (juce::jmax (0.0f, 0.5f + 0.5f * std::sin (roughPhase)), 1.5f);
                    const float swell = 0.4f + 0.6f * (0.5f + 0.5f * std::sin (lfoPhaseB));
                    const float level = 1.03f * stick * swell * voicePower;
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        scaryBandFilters[(size_t) channel].setCutoffFrequency (centre);
                        layer[channel] = scaryBandFilters[(size_t) channel].process (channel == 0 ? noiseLeft : noiseRight) * level;
                    }
                    break;
                }
                case 15: // Haunted Bells: random, slowly decaying inharmonic strikes
                {
                    const float ratios[4] { 1.0f, 2.76f, 5.40f, 8.93f };
                    const float amps[4] { 1.0f, 0.6f, 0.35f, 0.2f };
                    const float strikeChance = (0.18f + 1.6f * intensity) / sr;
                    if (0.5f * (noiseLeft + 1.0f) < strikeChance)
                    {
                        const float freqs[4] { 196.0f, 233.1f, 293.7f, 349.2f };
                        bellFreq = freqs[juce::jlimit (0, 3, (int) (0.5f * (noiseRight + 1.0f) * 4.0f))];
                        for (int k = 0; k < 4; ++k)
                            bellEnv[k] = amps[k];
                    }
                    float sum = 0.0f;
                    for (int k = 0; k < 4; ++k)
                    {
                        sum += bellEnv[k] * std::sin (bellPhase[k]);
                        bellPhase[k] += twoPi * bellFreq * ratios[k] / sr;
                        wrapPhase (bellPhase[k]);
                        bellEnv[k] *= bellDecay[k];
                    }
                    const float level = 0.031f * (0.3f + 0.7f * intensity);
                    layer[0] = layer[1] = sum * level;
                    break;
                }
                default:
                    break;
            }

            lfoPhaseA += lfoAStep;  wrapPhase (lfoPhaseA);
            lfoPhaseB += lfoBStep;  wrapPhase (lfoPhaseB);
            lfoPhaseC += lfoCStep;  wrapPhase (lfoPhaseC);
            lfoPhaseD += lfoDStep;  wrapPhase (lfoPhaseD);
            vibratoPhase += vibratoStep;  wrapPhase (vibratoPhase);
            roughPhase += roughStep;      wrapPhase (roughPhase);
        }

        float dry[2] { 0.0f, 0.0f };
        float highPassed[2] { 0.0f, 0.0f };
        float washInput[2] { 0.0f, 0.0f };
        float filtered[2] { 0.0f, 0.0f };
        float delayed[2] { 0.0f, 0.0f };
        for (int channel = 0; channel < channels; ++channel)
        {
            dry[channel] = buffer.getSample (channel, i);
            highPassed[channel] = highPassFilters[(size_t) channel].processSample (0, dry[channel]);
            washInput[channel] = washFilters[(size_t) channel].processSample (0, dry[channel]);
        }

        // JUCE Reverb API expects channel pointers plus a sample count.
        // This loop processes one frame at a time, so the sample count is 1.
        // The reverb runs wet-only, fed by the capped wash high-pass; the high-passed dry signal is added back at unity gain.
        // Graveyard voices are also fed into the reverb so they get a long haunted tail.
        float wet[2] { washInput[0] + layer[0] * 0.5f, washInput[1] + layer[1] * 0.5f };
        if (channels == 2)
            reverb.processStereo (&wet[0], &wet[1], 1);
        else
            reverb.processMono (&wet[0], 1);

        for (int channel = 0; channel < channels; ++channel)
            filtered[channel] = highPassed[channel] + wet[channel];

        const float feedback = feedbackBase * (0.5f + 0.5f * intensity);
        for (int channel = 0; channel < channels; ++channel)
        {
            if (hasDelay)
            {
                const float echo = delayLines[(size_t) channel].popSample (0);
                delayed[channel] = echo;
                feedbackDamp[channel] += 0.30f * (echo - feedbackDamp[channel]);
                delayLines[(size_t) channel].pushSample (0, filtered[channel] + feedbackDamp[channel] * feedback);
            }
            else
            {
                // Keep the delay buffers advancing so switching presets doesn't release stale repeats.
                delayLines[(size_t) channel].popSample (0);
                delayLines[(size_t) channel].pushSample (0, 0.0f);
                feedbackDamp[channel] = 0.0f;
            }
        }

        const float noiseAmount = (hasNoiseAndRiser ? (0.025f + 0.16f * intensity) * intensity : 0.0f) + corruption * 0.02f;

        float riserFrequency = 80.0f;
        float riserLevel = 0.0f;
        if (mode == 6)
        {
            // Extreme: noise and riser are driven directly by the intensity knob.
            riserFrequency = 80.0f + 9000.0f * intensity * intensity;
            riserLevel = intensity * intensity * 0.12f;
        }
        else if (hasNoiseAndRiser)
        {
            // Hard: a continual riser that keeps climbing and restarts, with short
            // fades at each end of the loop so the restart never clicks.
            riserRamp += 1.0f / (riserLoopSeconds * (float) currentSampleRate);
            if (riserRamp >= 1.0f)
                riserRamp -= 1.0f;
            const float fade = juce::jmin (1.0f, riserRamp / 0.03f, (1.0f - riserRamp) / 0.05f);
            riserFrequency = 80.0f + 9000.0f * riserRamp * riserRamp;
            riserLevel = (0.30f + 0.70f * intensity) * 0.10f * fade;
        }
        const float riser = hasNoiseAndRiser ? std::sin (riserPhase) * riserLevel : 0.0f;
        riserPhase += juce::MathConstants<float>::twoPi * riserFrequency / (float) currentSampleRate;
        if (riserPhase >= juce::MathConstants<float>::twoPi)
            riserPhase -= juce::MathConstants<float>::twoPi;

        const float drive = 1.0f + intensity * (graveyard ? 1.2f : (mode < 2 ? 1.8f : (mode < 4 ? 2.8f : 4.2f))) + corruption * 0.8f;
        // Level compensation: a hard-driven saturator is far louder than the dry signal
        // (measured +9 to +21 dB at full intensity), so scale it back as drive rises.
        if (drive < previousDrive || drive > previousDrive)
        {
            makeup = std::pow (drive, -0.55f);
            previousDrive = drive;
        }
        const float delayAmount = hasDelay ? intensity * (mode == 6 ? 0.32f : (graveyard ? 0.30f : 0.24f)) : 0.0f;
        const float reverbAmount = juce::jmin (0.9f, (graveyard ? 0.22f + intensity * 0.40f : 0.10f + intensity * 0.32f) + corruption * 0.15f);

        for (int channel = 0; channel < channels; ++channel)
        {
            const float noiseSample = (channel == 0) ? noiseLeft : noiseRight;
            // Noise and riser are added after the saturator at fixed, modest levels
            // instead of being amplified by the drive stage.
            const float saturated = std::tanh (filtered[channel] * drive) * makeup;
            float effected = saturated * (1.0f - reverbAmount * 0.35f - delayAmount * 0.35f)
                           + filtered[channel] * reverbAmount * 0.35f
                           + delayed[channel] * delayAmount
                           + layer[channel] * 0.7f
                           + noiseSample * noiseAmount * 0.45f
                           + riser * 0.55f;
            effected = softCeiling (effected);
            effected = juce::jmap (intensity, dry[channel], effected);
            // Exact dry bypass and smooth wet-to-dry transitions at preset changes.
            if (intensity <= 0.0f || mix <= 0.0f)
                buffer.setSample (channel, i, dry[channel]);
            else
                buffer.setSample (channel, i, dry[channel] * (1.0f - mix * presetFade)
                                             + effected * (mix * presetFade));
        }
    }
}

juce::AudioProcessorEditor* EndlessSmileInspiredAudioProcessor::createEditor()
{
    return new EndlessSmileInspiredAudioProcessorEditor (*this);
}
const juce::String EndlessSmileInspiredAudioProcessor::getName() const { return "Skell Smile"; }
bool EndlessSmileInspiredAudioProcessor::acceptsMidi() const { return false; }
bool EndlessSmileInspiredAudioProcessor::producesMidi() const { return false; }
bool EndlessSmileInspiredAudioProcessor::isMidiEffect() const { return false; }
double EndlessSmileInspiredAudioProcessor::getTailLengthSeconds() const { return 4.0; }
int EndlessSmileInspiredAudioProcessor::getNumPrograms() { return 1; }
int EndlessSmileInspiredAudioProcessor::getCurrentProgram() { return 0; }
void EndlessSmileInspiredAudioProcessor::setCurrentProgram (int) {}
const juce::String EndlessSmileInspiredAudioProcessor::getProgramName (int index)
{
    // The one host program is independent of the 16 internal preset choices.
    return index == 0 ? juce::String ("Default") : juce::String {};
}
void EndlessSmileInspiredAudioProcessor::changeProgramName (int, const juce::String&) {}
void EndlessSmileInspiredAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}
void EndlessSmileInspiredAudioProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml && xml->hasTagName (state.state.getType()))
        state.replaceState (juce::ValueTree::fromXml (*xml));
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new EndlessSmileInspiredAudioProcessor();
}
