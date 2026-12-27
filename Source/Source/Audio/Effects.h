#pragma once
#include <JuceHeader.h>
#include "AutoPitch.h"
using namespace juce;

enum Fx { Pitch, Gate, Comp, Low, Mid, High, Drive, Fuzz, Crush, Chorus, Flanger, Phaser, Trem, Delay, Verb, Wide, Vol, Limit, Shift, Harmony, DeEss, Gater, Wah, Amp, Echo, Shimmer, Reverse, NumFx };
static const char* names[] = { "AutoPitch","Noise Gate","Compressor","EQ Low","EQ Mid","EQ High","Overdrive","Fuzz",
  "Bitcrusher","Chorus","Flanger","Phaser","Tremolo","Delay","Reverb","Stereo Wide","Gain","Limiter","Pitch Shift","Harmonizer","DeEsser","Gater","Auto Wah","Amp + Cab","Filter Echo","Shimmer","Reverser" };

struct Params { std::atomic<bool> on[NumFx] {}; std::atomic<float> amt[NumFx];
  std::atomic<int> key { 0 }, scale { 0 }; std::atomic<float> bpm { 120 }, heard { 0 }, goal { 0 }; std::atomic<int> custom { -1 };
  Params() { for (auto& a : amt) a = 0.5f; } };

struct Chain {
  using Filter = dsp::ProcessorDuplicator<dsp::IIR::Filter<float>, dsp::IIR::Coefficients<float>>;
  Params& p; AutoPitch tune, shifter, harm, shim; std::vector<float> echo, rev; int ep = 0, rp = 0, gp = 0; float shimFb = 0, echoLp = 0, essLp = 0, essEnv = 0, wahEnv = 0, lo = 0, band = 0, cab1 = 0, cab2 = 0;
  dsp::Reverb shimVerb; AudioBuffer<float> wet { 2, 512 }; dsp::NoiseGate<float> gate; dsp::Compressor<float> comp; Filter eq[3];
  dsp::Chorus<float> chorus, flanger; dsp::Phaser<float> phaser; dsp::Reverb verb; dsp::Limiter<float> limiter;
  dsp::DelayLine<float> delay { 192000 }; double sr = 48000, lfo = 0; float held[2] {}; int count = 0;
  Chain (Params& pp) : p (pp) {}
  void prepare (double rate, int block) {
    sr = rate; tune = AutoPitch(); tune.sr = rate; delay.setMaximumDelayInSamples (192000);
    shifter = harm = shim = tune; echo.assign (size_t (rate * 0.375), 0); rev.assign (size_t (rate), 0); ep = rp = 0; shimVerb.prepare ({ rate, (uint32) block, 2 }); dsp::ProcessSpec s { rate, (uint32) block, 2 };
    gate.prepare (s); comp.prepare (s); for (auto& f : eq) f.prepare (s);
    chorus.prepare (s); flanger.prepare (s); phaser.prepare (s); verb.prepare (s); limiter.prepare (s); delay.prepare (s);
  }
  void process (AudioBuffer<float>& b) {
    const int n = b.getNumSamples(); auto* l = b.getWritePointer (0); auto* r = b.getWritePointer (1);
    dsp::AudioBlock<float> block (b); dsp::ProcessContextReplacing<float> c (block);
    auto on = [this] (Fx f) { return p.on[f].load(); };
    auto a = [this] (Fx f) { return p.amt[f].load(); };
    if (on (Pitch)) tune.custom = p.custom; if (on (Pitch)) for (int i = 0; i < n; ++i) l[i] = r[i] = tune.process (l[i], a (Pitch), p.key, p.scale);
    p.heard = on (Pitch) ? tune.heard : 0.0f; p.goal = tune.goal;
    if (on (Gate)) { gate.setThreshold (-70 + 50 * a (Gate)); gate.setRatio (10); gate.setAttack (2); gate.setRelease (100); gate.process (c); }
    if (on (Comp)) { comp.setThreshold (-40 * a (Comp)); comp.setRatio (4); comp.setAttack (5); comp.setRelease (120); comp.process (c); }
    const float k1 = float (1 - std::exp (-MathConstants<double>::twoPi * 5000 / sr));
    shifter.ratio = std::pow (2.0f, std::round (a (Shift) * 24 - 12) / 12);
    harm.ratio = std::pow (2.0f, (a (Harmony) < 0.33f ? 3 : a (Harmony) < 0.66f ? 4 : 7) / 12.0f); shim.ratio = 2;
    for (int i = 0; i < n; ++i) {
      float x = l[i];
      if (on (Shift)) x = shifter.shift (x);
      if (on (Harmony)) x = 0.75f * x + 0.5f * harm.shift (x);
      if (on (DeEss)) { essLp += k1 * (x - essLp); float hi = x - essLp; essEnv = jmax (std::abs (hi), essEnv * 0.995f);
        float limit = 0.2f - 0.18f * a (DeEss); if (essEnv > limit) x = essLp + hi * limit / essEnv; }
      if (on (Wah)) { wahEnv = jmax (std::abs (x), wahEnv * 0.999f);
        float f = 2 * (float) std::sin (MathConstants<double>::pi * (300 + 2500 * jmin (1.0f, wahEnv * 4 * a (Wah))) / sr);
        lo += f * band; float high = x - lo - 0.3f * band; band += f * high; x = band * 0.6f; }
      if (on (Amp)) { x = std::tanh (x * (2 + 40 * a (Amp))); cab1 += 0.45f * (x - cab1); cab2 += 0.45f * (cab1 - cab2); x = cab2 * 0.5f; }
      if (on (Reverse)) { int half = (int) rev.size() / 2; rev[(size_t) rp] = x;
        int back = (rp + (int) rev.size() - 1 - 2 * (rp % half)) % (int) rev.size();
        float w = (float) std::sin (MathConstants<double>::pi * (rp % half) / half); x += a (Reverse) * w * rev[(size_t) back]; rp = (rp + 1) % (int) rev.size(); }
      if (on (Gater)) { int step = int (sr * 15 / p.bpm.load()); if ((gp % step) > step / 2) x *= 1 - a (Gater); gp = (gp + 1) % (step * 16); }
      float d = echo[(size_t) ep]; echoLp += 0.25f * (d - echoLp); echo[(size_t) ep] = x + echoLp * 0.55f; ep = (ep + 1) % (int) echo.size();
      if (on (Echo)) x += echoLp * a (Echo);
      l[i] = r[i] = x;
    }
    using C = dsp::IIR::ArrayCoefficients<float>;
    for (int k = 0; k < 3; ++k) if (on (Fx (Low + k))) {
      float g = Decibels::decibelsToGain (24 * a (Fx (Low + k)) - 12);
      *eq[k].state = k == 0 ? C::makeLowShelf (sr, 200, 0.7f, g) : k == 1 ? C::makePeakFilter (sr, 1200, 0.8f, g) : C::makeHighShelf (sr, 5000, 0.7f, g);
      eq[k].process (c);
    }
    for (int i = 0; i < n; ++i) {
      if (count++ >= int (a (Crush) * 20)) { count = 0; held[0] = l[i]; held[1] = r[i]; }
      for (int ch = 0; ch < 2; ++ch) {
        float& x = ch ? r[i] : l[i];
        if (on (Drive)) x = std::tanh (x * (1 + 20 * a (Drive))) * 0.6f;
        if (on (Fuzz)) x = jlimit (-0.3f, 0.3f, x * (1 + 80 * a (Fuzz)));
        if (on (Crush)) { float q = std::pow (2.0f, 12 - 9 * a (Crush)); x = std::round (held[ch] * q) / q; }
      }
    }
    if (on (Chorus)) { chorus.setRate (1); chorus.setDepth (a (Chorus)); chorus.setCentreDelay (12); chorus.setFeedback (0); chorus.setMix (0.5f); chorus.process (c); }
    if (on (Flanger)) { flanger.setRate (0.3f); flanger.setDepth (a (Flanger)); flanger.setCentreDelay (2); flanger.setFeedback (0.7f); flanger.setMix (0.5f); flanger.process (c); }
    if (on (Phaser)) { phaser.setRate (0.5f); phaser.setDepth (a (Phaser)); phaser.setCentreFrequency (900); phaser.setFeedback (0.5f); phaser.setMix (0.5f); phaser.process (c); }
    for (int i = 0; i < n; ++i) {
      if (on (Trem)) { lfo += 5.0 / sr; lfo -= std::floor (lfo); float g = 1 - a (Trem) * (0.5f + 0.5f * (float) std::sin (lfo * MathConstants<double>::twoPi)); l[i] *= g; r[i] *= g; }
      for (int ch = 0; ch < 2; ++ch) {
        float& x = ch ? r[i] : l[i]; float d = delay.popSample (ch, float (sr * 0.33));
        delay.pushSample (ch, x + d * 0.4f); if (on (Delay)) x += d * a (Delay);
      }
    }
    if (on (Shimmer)) {
      for (int i = 0; i < n; ++i) { float x = shim.shift ((l[i] + r[i]) * 0.5f + shimFb * 0.3f); wet.setSample (0, i, x); wet.setSample (1, i, x); }
      auto wb = dsp::AudioBlock<float> (wet).getSubBlock (0, (size_t) n); Reverb::Parameters v; v.roomSize = 0.85f; v.wetLevel = 0.4f; v.dryLevel = 0; shimVerb.setParameters (v);
      shimVerb.process (dsp::ProcessContextReplacing<float> (wb)); shimFb = jlimit (-1.0f, 1.0f, wet.getSample (0, n - 1));
      for (int ch = 0; ch < 2; ++ch) b.addFrom (ch, 0, wet, ch, 0, n, a (Shimmer));
    }
    if (on (Verb)) { Reverb::Parameters v; v.roomSize = 0.7f; v.wetLevel = a (Verb) * 0.5f; v.dryLevel = 0.8f; verb.setParameters (v); verb.process (c); }
    if (on (Wide)) for (int i = 0; i < n; ++i) { // Haas-free mid/side widening
      float m = (l[i] + r[i]) * 0.5f, s = (l[i] - r[i]) * (0.5f + a (Wide)); l[i] = m + s; r[i] = m - s; }
    if (on (Vol)) b.applyGain (Decibels::decibelsToGain (36 * a (Vol) - 18));
    if (on (Limit)) { limiter.setThreshold (-12 * a (Limit)); limiter.setRelease (80); limiter.process (c); }
  }
};

