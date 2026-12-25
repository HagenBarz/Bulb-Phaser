/*
  ==============================================================================

    Bulb Phaser | PluginProcessor.h

  ==============================================================================
*/

#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <cmath>
#include <vector>

//==============================================================================
/*  Bulb Phaser-DSP (mono)

    Signalweg:  Preamp (Saettigung) -> DC-Blocker -> 4 Allpass-Stufen -> Mix -> Level

    Modulationskette (der eigentliche Charakter):
      LFO -> Lampen-/LED-Treiber -> Lichtleistung (Potenzgesetz) -> thermische Traegheit
          -> LDR-Leitwert (Potenzgesetz) -> asymmetrische LDR-Traegheit
          -> R_ldr -> Grenzfrequenz jeder Stufe  f = 1 / (2*pi*C*(R_fix + R_ldr))

    Vibrato-Pitch: Im Vibrato-Modus liegt im Wet-Pfad zusaetzlich eine kurze, modulierte
      Verzoegerung (Doppler). Ihr Hub folgt log(R_ldr) und damit exakt dem Opto-Zustand
      (gleiche Traegheit/Asymmetrie wie der Sweep). Pitch-Hub ~ Rate * Hub.

    Zwei Voicings:
      Vintage : Gluehlampe + CdS-LDR (traege, asymmetrisch, stark nichtlinear),
                asymmetrische Vorstufe, leicht gestauchter Sinus-LFO
      Modern  : generisches LED/LDR-Opto (schnell, sauber), reiner Sinus-LFO
*/
class BulbPhaserDSP
{
public:
    BulbPhaserDSP() { prepare (44100.0); }

    void prepare (double sampleRate);
    void reset();
    void process (float* samples, int numSamples,
                  float rateHz, float intensity01,
                  int mode, int character,
                  float levelDb);
    void process (float* const* channelData, int numChannels, int numSamples,
                  float rateHz, float intensity01,
                  int mode, int character,
                  float levelDb);

private:
    static constexpr int kMaxChannels = 2;
    struct StageDef { float capNF; float rFixOhm; };

    struct Voicing
    {
        // Lampe / LED
        float lampBias;        // Ruhespannung (0..1)
        float lampSwing;       // max. LFO-Hub bei Intensity = 100 %
        float lampExp;         // Treiberspannung -> Lichtleistung
        float lampAttackMs;    // thermische Traegheit (Aufheizen)
        float lampReleaseMs;   // thermische Traegheit (Abkuehlen)
        // LDR
        float ldrAttackMs;     // Widerstand faellt (heller): schnell
        float ldrReleaseMs;    // Widerstand steigt (dunkler): langsam
        float ldrGamma;        // Leitwert ~ Licht^gamma
        float ldrBrightMin;    // Mindestwiderstand bei maximaler Helligkeit (Ohm)
        float ldrDarkMax;      // Maximaler Dunkelwiderstand (Ohm)
        // LFO
        float lfoSoftness;     // 0 = reiner Sinus, >0 = gestauchter Sinus
        float lfoSkew;         // 0 = symmetrisch, >0 = asymmetrischer Shin-ei Throb
        // Vorstufe & Saettigung
        float preDrive;        // Saettigungsgrad (Warmth / Harmonische)
        float preBias;         // >0 = asymmetrisch (gerade Harmonische)
        // Doppler-Pitch (Leslie-Effekt)
        float vibDepthMs;      // Delay-Hub bei Intensity = 100 % (Vibrato-Modus)
        float chorusDoppler;   // Anteil des Doppler-Delays im Chorus-Modus (echter Leslie-Swirl)
        // Chaos & Fluktuation
        float chaosAmount;     // 0 = synchron (Modern), 1 = volle Bauteiltoleranz (Vintage)
        float thermalFluct;    // Thermisches Gluehfaden-Rauschen (0 = aus)
        // Regler-Kennlinie
        float intensityCurve;  // Exponent fuer musikalisch gleichmaessigen Reglerweg
        // Vintage Tone-Suck (Eingangsimpedanz-Bedaempfung der Hoehen)
        float toneFilterCutoff; // z.B. 5500 Hz fuer Vintage, 0 = aus (Modern)
        float toneShelfDirect;  // z.B. 0.80f fuer Vintage, 1.0f = aus (Modern)
        // Eigene Stufen-Abstimmung pro Voicing
        StageDef stages[4];
    };

    // Vorberechnete samplerate- und voicing-abhaengige Konstanten (vermeidet exp/pow/log/tanh im Audio-Thread)
    struct VoicingCache
    {
        float lampAtt = 0.0f, lampRel = 0.0f;
        float ldrAtt[4] { 0.0f, 0.0f, 0.0f, 0.0f };
        float ldrRel[4] { 0.0f, 0.0f, 0.0f, 0.0f };
        float sensMult[4] { 1.0f, 1.0f, 1.0f, 1.0f };
        float gammaEff[4] { 1.0f, 1.0f, 1.0f, 1.0f };
        float stageFreqNum[4] { 1.0f, 1.0f, 1.0f, 1.0f }; // 1 / (2 * pi * C_k)
        bool  hasPreamp = false;
        float preOffset = 0.0f, preNorm = 1.0f;
        bool  useToneFilter = false;
        float toneCoef = 0.0f, toneShelfDirect = 1.0f, toneShelfFilt = 0.0f;
        float lfoNorm = 1.0f;
        float tauLamp = 0.0f, tauLdr = 0.0f;
        float dSamp = 0.0f;
        float rRest = 1.0f, invRRest = 1.0f, invUScale = 1.0f;
    };

    struct ChannelState
    {
        float apState[4] { 0.0f, 0.0f, 0.0f, 0.0f };
        float toneY = 0.0f;
        float dcX = 0.0f, dcY = 0.0f;
        std::vector<float> delayBuf;
        int   delayWrite = 0;
        float dryPrev = 0.0f;
    };

    static constexpr int   kChunk     = 16;        // Controlrate: fs / 16

    static constexpr Voicing kVintage {
        0.55f, 0.48f, 2.2f,  8.0f, 14.0f,
        5.0f, 22.0f, 0.80f, 1800.0f, 26000.0f,
        1.0f, 0.30f, 0.60f, 0.05f,
        0.95f, 0.50f, 1.0f, 0.030f, 1.15f,
        5500.0f, 0.80f,
        { { 15.0f, 2200.0f }, { 220.0f, 1200.0f }, { 0.47f, 1500.0f }, { 4.7f, 2000.0f } }
    };

    static constexpr Voicing kModern {
        0.50f, 0.48f, 1.5f,  1.0f,  1.0f,
        4.0f, 15.0f, 0.72f, 2000.0f, 30000.0f,
        0.0f, 0.00f, 0.00f, 0.00f,
        0.60f, 0.35f, 0.0f, 0.000f, 1.00f,
        0.0f, 1.0f,
        { { 15.0f, 2200.0f }, {  47.0f, 2000.0f }, { 4.7f, 2200.0f }, { 1.5f, 2000.0f } }
    };

    // Wahrgenommene Intensitaet: Ausgewogene Kompensation der thermischen/LDR-Traegheit bei schnellen Sweeps
    static constexpr float kRateComp       = 0.75f; // Harmonische Kompensation ohne Uebersteuern/Flatlining
    static constexpr float kMaxRateBoost   = 2.8f;  // Ausgewogene Obergrenze fuer vollen Leslie-Sweep

    static float onePoleCoef (float timeMs, float dtSec);
    static float ldrResistance (const Voicing& v, float conductance);
    static float resistanceAtDrive (const Voicing& v, float drive);
    static inline float fastTanh (float x) noexcept
    {
        const float xc = std::clamp (x, -4.97f, 4.97f);
        const float x2 = xc * xc;
        return xc * (945.0f + x2 * (105.0f + x2)) / (945.0f + x2 * (420.0f + 15.0f * x2));
    }

    void buildVoicingCache (int idx, const Voicing& v, float dtChunk);

    double fs = 44100.0;
    float  invFs = 1.0f / 44100.0f;
    float  piOverFs = 3.14159265358979f / 44100.0f;
    float  fcMax = 0.45f * 44100.0f;
    bool   primed = false;

    VoicingCache vCache[2];
    ChannelState chan[kMaxChannels];
    int   delayMask = 0;

    double lfoPhase = 0.0;
    float  rateSm = 0.5f, intensitySm = 0.5f;
    float  rateCoef = 0.99f, intCoef = 0.99f;
    float  cachedRateForBoost = -1.0f, cachedRateBoost = 1.0f;
    int    cachedCharacterForBoost = -1;

    float  cachedLevelDb = -999.0f, cachedLevelTarget = 1.0f;

    float lampState = 0.0f;
    float ldrState[4] { 0.0f, 0.0f, 0.0f, 0.0f };
    float flucState = 0.0f, flucTarget = 0.0f;
    uint32_t rngSeed = 123456789;

    float aCur[4] { 0.0f, 0.0f, 0.0f, 0.0f };

    float dcCoef = 0.999f;
    float levelSm = 1.0f, dryGainSm = 0.7071f, wetGainSm = 0.7071f;
    float smoothChunkCoef = 0.98f;
    float vibAmountSm = 0.0f;
    float vibChunkCoef = 0.99f;
    float uCur = 0.0f;
    float dCur = 1.0f;
};

//==============================================================================
class BulbPhaserAudioProcessor : public juce::AudioProcessor
{
public:
    BulbPhaserAudioProcessor();
    ~BulbPhaserAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    BulbPhaserDSP dsp;

    std::atomic<float>* pLevel     = nullptr;
    std::atomic<float>* pRate      = nullptr;
    std::atomic<float>* pIntensity = nullptr;
    std::atomic<float>* pMode      = nullptr;
    std::atomic<float>* pCharacter = nullptr;
    std::atomic<float>* pBypassed  = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BulbPhaserAudioProcessor)
};
