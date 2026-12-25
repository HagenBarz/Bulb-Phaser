/*
  ==============================================================================

    Bulb Phaser | PluginProcessor.cpp

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
// DSP-BEGIN
namespace
{
    constexpr double kTwoPi  = 6.283185307179586;
    constexpr float  kPiF    = 3.14159265358979f;
    constexpr float  kTolSens[4]  { 1.06f, 0.90f, 1.14f, 0.94f };
    constexpr float  kTolGamma[4] { 1.04f, 0.95f, 1.07f, 0.97f };
    constexpr float  kTolAtt[4]   { 0.90f, 1.15f, 0.85f, 1.10f };
    constexpr float  kTolRel[4]   { 0.92f, 1.20f, 0.88f, 1.12f };
}

float BulbPhaserDSP::onePoleCoef (float timeMs, float dtSec)
{
    return std::exp (-dtSec / (0.001f * timeMs));
}

float BulbPhaserDSP::ldrResistance (const Voicing& v, float g)
{
    return std::clamp (v.ldrBrightMin / std::max (g, 1.0e-4f), v.ldrBrightMin, v.ldrDarkMax);
}

float BulbPhaserDSP::resistanceAtDrive (const Voicing& v, float drive)
{
    const float light = std::pow (std::max (0.02f, drive), v.lampExp);
    return ldrResistance (v, std::pow (light, v.ldrGamma));
}

void BulbPhaserDSP::buildVoicingCache (int idx, const Voicing& v, float dtChunk)
{
    VoicingCache& vc = vCache[idx];

    vc.lampAtt = onePoleCoef (v.lampAttackMs,  dtChunk);
    vc.lampRel = onePoleCoef (v.lampReleaseMs, dtChunk);

    for (int k = 0; k < 4; ++k)
    {
        vc.sensMult[k]     = 1.0f + v.chaosAmount * (kTolSens[k] - 1.0f);
        vc.gammaEff[k]     = v.ldrGamma * (1.0f + v.chaosAmount * (kTolGamma[k] - 1.0f));
        const float attMs  = v.ldrAttackMs  * (1.0f + v.chaosAmount * (kTolAtt[k] - 1.0f));
        const float relMs  = v.ldrReleaseMs * (1.0f + v.chaosAmount * (kTolRel[k] - 1.0f));
        vc.ldrAtt[k]       = onePoleCoef (attMs, dtChunk);
        vc.ldrRel[k]       = onePoleCoef (relMs, dtChunk);
        vc.stageFreqNum[k] = 1.0f / ((float) kTwoPi * (v.stages[k].capNF * 1.0e-9f));
    }

    vc.hasPreamp = (v.preDrive > 0.001f);
    vc.preOffset = vc.hasPreamp ? fastTanh (v.preDrive * v.preBias) : 0.0f;
    vc.preNorm   = vc.hasPreamp ? 1.0f / (v.preDrive * (1.0f - vc.preOffset * vc.preOffset)) : 1.0f;

    vc.useToneFilter   = (v.toneFilterCutoff > 0.0f && v.toneShelfDirect < 0.999f);
    vc.toneCoef        = vc.useToneFilter ? std::exp (-(float) kTwoPi * v.toneFilterCutoff / (float) fs) : 0.0f;
    vc.toneShelfDirect = v.toneShelfDirect;
    vc.toneShelfFilt   = 1.0f - v.toneShelfDirect;

    vc.lfoNorm = (v.lfoSoftness > 0.0f) ? 1.0f / std::tanh (v.lfoSoftness) : 1.0f;

    vc.tauLamp = 0.0005f * (v.lampAttackMs + v.lampReleaseMs);
    vc.tauLdr  = 0.0005f * (v.ldrAttackMs  + v.ldrReleaseMs);

    vc.dSamp    = 0.001f * v.vibDepthMs * (float) fs;
    vc.rRest    = resistanceAtDrive (v, v.lampBias);
    vc.invRRest = 1.0f / vc.rRest;

    const float rBright = resistanceAtDrive (v, v.lampBias + v.lampSwing);
    const float rDark   = resistanceAtDrive (v, v.lampBias - v.lampSwing);
    const float uScale  = 0.5f * std::log (rDark / rBright);
    vc.invUScale        = 1.0f / uScale;
}

void BulbPhaserDSP::prepare (double sampleRate)
{
    fs       = (sampleRate > 0.0) ? sampleRate : 44100.0;
    invFs    = 1.0f / (float) fs;
    piOverFs = kPiF * invFs;
    fcMax    = 0.45f * (float) fs;

    int size = 256;
    while (size < (int) (0.006 * fs) + 8) size <<= 1;      // >= 6 ms Platz
    for (auto& c : chan)
        c.delayBuf.assign ((size_t) size, 0.0f);
    delayMask = size - 1;

    const float dtChunk = (float) kChunk * invFs;
    rateCoef        = onePoleCoef (60.0f,  dtChunk);
    intCoef         = onePoleCoef (30.0f,  dtChunk);
    vibChunkCoef    = onePoleCoef (100.0f, dtChunk);       // 100 ms: weiches Ein-/Ausblenden
    smoothChunkCoef = onePoleCoef (20.0f,  dtChunk);       // 20 ms Glaettung
    dcCoef          = std::exp (-(float) kTwoPi * 5.0f * invFs); // ~5 Hz Hochpass

    buildVoicingCache (0, kModern,  dtChunk);
    buildVoicingCache (1, kVintage, dtChunk);

    cachedRateForBoost      = -1.0f;
    cachedCharacterForBoost = -1;
    reset();
}

void BulbPhaserDSP::reset()
{
    primed     = false;
    lfoPhase   = 0.0;
    lampState  = 0.0f;
    for (auto& s : ldrState) s = 0.0f;
    flucState  = 0.0f;
    flucTarget = 0.0f;
    uCur       = 0.0f;
    dCur       = 1.0f;

    for (auto& c : chan)
    {
        for (auto& s : c.apState) s = 0.0f;
        c.toneY = 0.0f;
        c.dcX = c.dcY = 0.0f;
        std::fill (c.delayBuf.begin(), c.delayBuf.end(), 0.0f);
        c.delayWrite = 0;
        c.dryPrev = 0.0f;
    }
}

void BulbPhaserDSP::process (float* samples, int numSamples,
                             float rateHz, float intensity01,
                             int mode, int character,
                             float levelDb)
{
    process (&samples, 1, numSamples, rateHz, intensity01, mode, character, levelDb);
}

void BulbPhaserDSP::process (float* const* channelData, int numChannels, int numSamples,
                             float rateHz, float intensity01,
                             int mode, int character,
                             float levelDb)
{
    if (channelData == nullptr || numChannels <= 0 || numSamples <= 0)
        return;

    const int chCount = std::min (numChannels, kMaxChannels);
    if (chan[0].delayBuf.empty())
        prepare (fs);

    const int charIdx = (character == 1) ? 1 : 0;
    const Voicing&      v  = (charIdx == 1) ? kVintage : kModern;
    const VoicingCache& vc = vCache[charIdx];

    if (std::abs (levelDb - cachedLevelDb) > 1.0e-4f)
    {
        cachedLevelDb     = levelDb;
        cachedLevelTarget = std::pow (10.0f, levelDb * 0.05f);
    }
    const float levelTarget = cachedLevelTarget;
    const float dryTarget   = (mode == 1) ? 0.0f : 0.7071f;   // Chorus: pegelkompensiert (~ +3 dB), Vibrato: nur Wet
    const float wetTarget   = (mode == 1) ? 1.0f : 0.7071f;
    const float vibTarget   = (mode == 1) ? 1.0f : v.chorusDoppler;
    const float dMax        = (float) delayMask - 4.0f;

    if (! primed)
    {
        rateSm      = rateHz;
        intensitySm = intensity01;
        levelSm     = levelTarget;
        dryGainSm   = dryTarget;
        wetGainSm   = wetTarget;

        lampState = std::pow (v.lampBias, v.lampExp);   // LFO-Phase 0 -> Ruhespannung
        for (int k = 0; k < 4; ++k)
        {
            ldrState[k] = std::pow (lampState, vc.gammaEff[k]) * vc.sensMult[k];

            const float rLdrK = std::clamp (v.ldrBrightMin / std::max (ldrState[k], 1.0e-4f),
                                            v.ldrBrightMin, v.ldrDarkMax);
            const float rTot  = v.stages[k].rFixOhm + rLdrK;
            const float fc    = std::clamp (vc.stageFreqNum[k] / rTot, 10.0f, fcMax);
            const float t     = std::tan (fc * piOverFs);
            aCur[k]           = (t - 1.0f) / (t + 1.0f);
        }

        vibAmountSm = vibTarget;
        uCur        = 0.0f;
        dCur        = std::clamp (1.0f + vibAmountSm * vc.dSamp, 1.0f, dMax);
        flucState   = 0.0f;
        flucTarget  = 0.0f;
        primed      = true;
    }

    for (int pos = 0; pos < numSamples; pos += kChunk)
    {
        const int   n    = std::min (kChunk, numSamples - pos);
        const float invN = (n == kChunk) ? (1.0f / (float) kChunk) : (1.0f / (float) n);

        // ---------------- Controlrate (1x gemeinsam fuer alle Kanaele) ----------------
        rateSm      = rateHz      + rateCoef * (rateSm      - rateHz);
        intensitySm = intensity01 + intCoef  * (intensitySm - intensity01);

        lfoPhase += (double) rateSm * (double) n * (double) invFs;
        lfoPhase -= std::floor (lfoPhase);

        // LFO: Warping/Skew fuer originalgetreue Shin-ei Phasenverzerrung (laengeres Tal, zuegiger Anstieg)
        float warpedPhase = (float) lfoPhase;
        if (v.lfoSkew > 0.0f)
        {
            warpedPhase -= v.lfoSkew * 0.15915494f * (float) std::sin (kTwoPi * lfoPhase);
            warpedPhase -= std::floor (warpedPhase);
        }

        float lfo = (float) std::sin (kTwoPi * warpedPhase);
        if (v.lfoSoftness > 0.0f)
            lfo = fastTanh (v.lfoSoftness * lfo) * vc.lfoNorm;

        // Thermische Mikro-Fluktuation der Gluehlampe (Chaos / organischer Drift)
        if (v.thermalFluct > 0.0f)
        {
            rngSeed = rngSeed * 1664525u + 1013904223u;
            const float rnd = ((float) (rngSeed >> 16) * (1.0f / 32768.0f)) - 1.0f;
            flucTarget = rnd * v.thermalFluct;
            flucState += 0.04f * (flucTarget - flucState);
        }
        else
        {
            flucState = 0.0f;
        }

        // Wahrgenommene Tiefe: Rate-Boost wird gecacht, solange Rate und Voicing konstant sind
        if (std::abs (rateSm - cachedRateForBoost) > 1.0e-5f || charIdx != cachedCharacterForBoost)
        {
            cachedRateForBoost      = rateSm;
            cachedCharacterForBoost = charIdx;
            const float wRate       = (float) kTwoPi * rateSm;
            const float x1          = wRate * vc.tauLamp;
            const float x2          = wRate * vc.tauLdr;
            cachedRateBoost         = std::min (kMaxRateBoost,
                                                std::pow (std::sqrt ((1.0f + x1 * x1) * (1.0f + x2 * x2)), kRateComp));
        }

        const float intClamped = std::max (intensitySm, 0.0f);
        const float intShaped  = (std::abs (v.intensityCurve - 1.0f) < 1.0e-5f)
                                     ? intClamped
                                     : std::pow (intClamped, v.intensityCurve);
        const float depth      = intShaped * cachedRateBoost;

        // Lampe/LED: Ruhespannung + Drift + LFO-Hub. Die Lampe geht nie ganz aus -> kein Kollaps am Minimum.
        const float drive       = std::clamp (v.lampBias + flucState + v.lampSwing * depth * lfo, 0.015f, 1.0f);
        const float lightTarget = std::pow (drive, v.lampExp);
        lampState = lightTarget + (lightTarget > lampState ? vc.lampAtt : vc.lampRel) * (lampState - lightTarget);

        // 4 individuelle LDRs: Modern berechnet pow() nur 1x, Vintage nutzt 1x log2() + 4x exp2()
        float aTarget[4], da[4];
        float avgConductance = 0.0f;

        if (v.chaosAmount <= 0.0f)
        {
            const float gTarget = std::pow (lampState, v.ldrGamma);
            const float s       = gTarget + (gTarget > ldrState[0] ? vc.ldrAtt[0] : vc.ldrRel[0]) * (ldrState[0] - gTarget);
            ldrState[0] = ldrState[1] = ldrState[2] = ldrState[3] = s;
            avgConductance = s;
        }
        else
        {
            const float log2Lamp = std::log2 (std::max (lampState, 1.0e-12f));
            for (int k = 0; k < 4; ++k)
            {
                const float gTarget = std::exp2 (vc.gammaEff[k] * log2Lamp) * vc.sensMult[k];
                ldrState[k] = gTarget + (gTarget > ldrState[k] ? vc.ldrAtt[k] : vc.ldrRel[k]) * (ldrState[k] - gTarget);
                avgConductance += ldrState[k];
            }
            avgConductance *= 0.25f;
        }

        for (int k = 0; k < 4; ++k)
        {
            const float rLdrK = std::clamp (v.ldrBrightMin / std::max (ldrState[k], 1.0e-4f),
                                            v.ldrBrightMin, v.ldrDarkMax);
            const float rTot  = v.stages[k].rFixOhm + rLdrK;
            const float fc    = std::clamp (vc.stageFreqNum[k] / rTot, 10.0f, fcMax);
            const float t     = std::tan (fc * piOverFs);
            aTarget[k]        = (t - 1.0f) / (t + 1.0f);
            da[k]             = (aTarget[k] - aCur[k]) * invN;
        }

        const float rAvg       = std::clamp (v.ldrBrightMin / std::max (avgConductance, 1.0e-4f),
                                             v.ldrBrightMin, v.ldrDarkMax);
        const float uTarget    = std::log (rAvg * vc.invRRest) * vc.invUScale;
        vibAmountSm            = vibTarget + vibChunkCoef * (vibAmountSm - vibTarget);
        const float rawDTarget = 1.0f + vibAmountSm * vc.dSamp * std::max (0.0f, 1.0f + uTarget);
        const float dTarget    = std::isfinite (rawDTarget) ? std::clamp (rawDTarget, 1.0f, dMax) : 1.0f;
        const float dd         = (dTarget - dCur) * invN;

        // Kombinierte Dry/Wet-Ausgangsgains auf Controlrate glaetten und ueber den Chunk interpolieren
        const float effDryStart = dryGainSm * levelSm;
        const float effWetStart = wetGainSm * levelSm;
        levelSm   = levelTarget + smoothChunkCoef * (levelSm   - levelTarget);
        dryGainSm = dryTarget   + smoothChunkCoef * (dryGainSm - dryTarget);
        wetGainSm = wetTarget   + smoothChunkCoef * (wetGainSm - wetTarget);
        const float effDryEnd   = dryGainSm * levelSm;
        const float effWetEnd   = wetGainSm * levelSm;
        const float dEffDry     = (effDryEnd - effDryStart) * invN;
        const float dEffWet     = (effWetEnd - effWetStart) * invN;

        // ---------------- Audiorate (pro Kanal, komplett in lokalen Registern) ----------------
        const float da0 = da[0], da1 = da[1], da2 = da[2], da3 = da[3];
        const int   mask = delayMask;
        const float dcC  = dcCoef;

        for (int ch = 0; ch < chCount; ++ch)
        {
            float* __restrict p = channelData[ch] + pos;
            ChannelState& cs    = chan[ch];
            float* __restrict dBuf = cs.delayBuf.data();

            float a0 = aCur[0], a1 = aCur[1], a2 = aCur[2], a3 = aCur[3];
            float ap0 = cs.apState[0], ap1 = cs.apState[1], ap2 = cs.apState[2], ap3 = cs.apState[3];
            float dcX = cs.dcX, dcY = cs.dcY;
            float dryPrev = cs.dryPrev;
            int   dWrite  = cs.delayWrite;
            float d       = dCur;
            float gDry    = effDryStart;
            float gWet    = effWetStart;

            if (vc.hasPreamp || vc.useToneFilter)
            {
                float toneY = cs.toneY;
                const float tCoef       = vc.toneCoef;
                const float tDirect     = vc.toneShelfDirect;
                const float tFilt       = vc.toneShelfFilt;
                const float pDrive      = v.preDrive;
                const float pBias       = v.preBias;
                const float pOffset     = vc.preOffset;
                const float pNorm       = vc.preNorm;

                for (int i = 0; i < n; ++i)
                {
                    const float x = std::isfinite (p[i]) ? p[i] : 0.0f;

                    toneY = x + tCoef * (toneY - x);
                    const float inSig = tDirect * x + tFilt * toneY;
                    const float sat   = (fastTanh (pDrive * (inSig + pBias)) - pOffset) * pNorm;

                    const float dry = sat - dcX + dcC * dcY;
                    dcX = sat;
                    dcY = dry;

                    a0 += da0; const float y0 = a0 * dry + ap0; ap0 = dry - a0 * y0;
                    a1 += da1; const float y1 = a1 * y0  + ap1; ap1 = y0  - a1 * y1;
                    a2 += da2; const float y2 = a2 * y1  + ap2; ap2 = y1  - a2 * y2;
                    a3 += da3; const float y3 = a3 * y2  + ap3; ap3 = y2  - a3 * y3;

                    d += dd;
                    dBuf[(size_t) dWrite] = y3;
                    const int   di  = (int) d;
                    const float fr  = d - (float) di;
                    const int   m   = dWrite - di + mask + 1;
                    const float ym1 = dBuf[(size_t) ((m + 1) & mask)];
                    const float s0  = dBuf[(size_t) ( m      & mask)];
                    const float s1  = dBuf[(size_t) ((m - 1) & mask)];
                    const float s2  = dBuf[(size_t) ((m - 2) & mask)];
                    const float c1  = 0.5f * (s1 - ym1);
                    const float c2  = ym1 - 2.5f * s0 + 2.0f * s1 - 0.5f * s2;
                    const float c3  = 0.5f * (s2 - ym1) + 1.5f * (s0 - s1);
                    const float w   = ((c3 * fr + c2) * fr + c1) * fr + s0;
                    dWrite = (dWrite + 1) & mask;

                    const float dryD = dryPrev;
                    dryPrev = dry;

                    gDry += dEffDry;
                    gWet += dEffWet;
                    p[i] = gDry * dryD + gWet * w;
                }
                cs.toneY = toneY;
            }
            else
            {
                for (int i = 0; i < n; ++i)
                {
                    const float sat = std::isfinite (p[i]) ? p[i] : 0.0f;

                    const float dry = sat - dcX + dcC * dcY;
                    dcX = sat;
                    dcY = dry;

                    a0 += da0; const float y0 = a0 * dry + ap0; ap0 = dry - a0 * y0;
                    a1 += da1; const float y1 = a1 * y0  + ap1; ap1 = y0  - a1 * y1;
                    a2 += da2; const float y2 = a2 * y1  + ap2; ap2 = y1  - a2 * y2;
                    a3 += da3; const float y3 = a3 * y2  + ap3; ap3 = y2  - a3 * y3;

                    d += dd;
                    dBuf[(size_t) dWrite] = y3;
                    const int   di  = (int) d;
                    const float fr  = d - (float) di;
                    const int   m   = dWrite - di + mask + 1;
                    const float ym1 = dBuf[(size_t) ((m + 1) & mask)];
                    const float s0  = dBuf[(size_t) ( m      & mask)];
                    const float s1  = dBuf[(size_t) ((m - 1) & mask)];
                    const float s2  = dBuf[(size_t) ((m - 2) & mask)];
                    const float c1  = 0.5f * (s1 - ym1);
                    const float c2  = ym1 - 2.5f * s0 + 2.0f * s1 - 0.5f * s2;
                    const float c3  = 0.5f * (s2 - ym1) + 1.5f * (s0 - s1);
                    const float w   = ((c3 * fr + c2) * fr + c1) * fr + s0;
                    dWrite = (dWrite + 1) & mask;

                    const float dryD = dryPrev;
                    dryPrev = dry;

                    gDry += dEffDry;
                    gWet += dEffWet;
                    p[i] = gDry * dryD + gWet * w;
                }
            }

            cs.apState[0] = ap0; cs.apState[1] = ap1; cs.apState[2] = ap2; cs.apState[3] = ap3;
            cs.dcX        = dcX; cs.dcY        = dcY;
            cs.dryPrev    = dryPrev;
            cs.delayWrite = dWrite;
        }

        for (int k = 0; k < 4; ++k)
            aCur[k] = aTarget[k];
        uCur = uTarget;
        dCur = dTarget;
    }
}
// DSP-END

//==============================================================================
BulbPhaserAudioProcessor::BulbPhaserAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
    : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
#endif
{
    pLevel     = apvts.getRawParameterValue ("level");
    pRate      = apvts.getRawParameterValue ("rate");
    pIntensity = apvts.getRawParameterValue ("intensity");
    pMode      = apvts.getRawParameterValue ("mode");
    pCharacter = apvts.getRawParameterValue ("character");
    pBypassed  = apvts.getRawParameterValue ("bypassed");
}

BulbPhaserAudioProcessor::~BulbPhaserAudioProcessor() {}

juce::AudioProcessorValueTreeState::ParameterLayout
BulbPhaserAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "level", 1 }, "Level",
        juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f));

    juce::NormalisableRange<float> rateRange (0.05f, 10.0f, 0.001f);
    rateRange.setSkewForCentre (5.0f);
    params.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "rate", 1 }, "Rate", rateRange, 0.5f));

    params.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "intensity", 1 }, "Intensity",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f));

    params.push_back (std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "mode", 1 }, "Mode",
        juce::StringArray { "Chorus", "Vibrato" }, 0));

    params.push_back (std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "character", 1 }, "Character",
        juce::StringArray { "Modern", "Vintage" }, 0));

    params.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "bypassed", 1 }, "Bypass", false));

    return { params.begin(), params.end() };
}

void BulbPhaserAudioProcessor::prepareToPlay (double sampleRate, int)
{
    dsp.prepare (sampleRate);
}

void BulbPhaserAudioProcessor::releaseResources() {}

#ifndef JucePlugin_PreferredChannelConfigurations
bool BulbPhaserAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::mono()
     && mainOut != juce::AudioChannelSet::stereo())
        return false;

   #if ! JucePlugin_IsSynth
    if (mainOut != layouts.getMainInputChannelSet())
        return false;
   #endif

    return true;
}
#endif

void BulbPhaserAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int inputChannels  = getTotalNumInputChannels();
    const int outputChannels = getTotalNumOutputChannels();
    const int numSamples     = buffer.getNumSamples();

    for (int channel = inputChannels; channel < outputChannels; ++channel)
        buffer.clear (channel, 0, numSamples);

    if (numSamples <= 0)
        return;

    const bool bypassed = pBypassed->load (std::memory_order_relaxed) > 0.5f;
    if (bypassed)
        return;

    const float rate      = pRate->load      (std::memory_order_relaxed);
    const float intensity = pIntensity->load (std::memory_order_relaxed) * 0.01f;
    const int   mode      = (int) pMode->load      (std::memory_order_relaxed);
    const int   character = (int) pCharacter->load (std::memory_order_relaxed);
    const float levelDb   = pLevel->load     (std::memory_order_relaxed);

    // Maximal so viele Kanaele verarbeiten, wie DSP-Kanaele und Buffer-Kanaele vorhanden sind (max. 2)
    const int numCh = std::min ({ inputChannels, outputChannels, buffer.getNumChannels(), 2 });
    if (numCh > 0)
        dsp.process (buffer.getArrayOfWritePointers(), numCh, numSamples,
                     rate, intensity, mode, character, levelDb);
}

juce::AudioProcessorEditor* BulbPhaserAudioProcessor::createEditor()
{
    return new BulbPhaserAudioProcessorEditor (*this);
}

bool BulbPhaserAudioProcessor::hasEditor() const { return true; }
const juce::String BulbPhaserAudioProcessor::getName() const { return "Bulb Phaser"; }
bool BulbPhaserAudioProcessor::acceptsMidi() const { return false; }
bool BulbPhaserAudioProcessor::producesMidi() const { return false; }
bool BulbPhaserAudioProcessor::isMidiEffect() const { return false; }
double BulbPhaserAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int BulbPhaserAudioProcessor::getNumPrograms() { return 1; }
int BulbPhaserAudioProcessor::getCurrentProgram() { return 0; }
void BulbPhaserAudioProcessor::setCurrentProgram (int) {}
const juce::String BulbPhaserAudioProcessor::getProgramName (int) { return {}; }
void BulbPhaserAudioProcessor::changeProgramName (int, const juce::String&) {}

juce::AudioProcessorParameter*
BulbPhaserAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter ("bypassed");
}

void BulbPhaserAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void BulbPhaserAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BulbPhaserAudioProcessor();
}
