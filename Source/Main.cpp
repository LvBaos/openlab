#include <JuceHeader.h>
using namespace juce;

enum Fx { Pitch, Gate, Comp, Low, Mid, High, Drive, Fuzz, Crush, Chorus, Flanger, Phaser, Trem, Delay, Verb, Wide, Vol, Limit, Shift, Harmony, DeEss, Gater, Wah, Amp, Echo, Shimmer, Reverse, NumFx };
static const char* names[] = { "AutoPitch","Noise Gate","Compressor","EQ Low","EQ Mid","EQ High","Overdrive","Fuzz",
  "Bitcrusher","Chorus","Flanger","Phaser","Tremolo","Delay","Reverb","Stereo Wide","Gain","Limiter","Pitch Shift","Harmonizer","DeEsser","Gater","Auto Wah","Amp + Cab","Filter Echo","Shimmer","Reverser" };

struct Params { std::atomic<bool> on[NumFx] {}; std::atomic<float> amt[NumFx];
  std::atomic<int> key { 0 }, scale { 0 }; std::atomic<float> bpm { 120 };
  Params() { for (auto& a : amt) a = 0.5f; } };

// YIN-style detector + two-head delay-line shifter
struct AutoPitch {
  static constexpr int N = 2048, R = 8192;
  float hist[N] {}, ring[R] {}; int h = 0, w = 0; double sr = 48000; float phase = 0, ratio = 1, target = 1;
  void detect (int key, int scale) {
    float x[N]; for (int i = 0; i < N; ++i) x[i] = hist[(h + i) % N];
    int lo = int (sr / 900), hi = jmin (int (sr / 70), N / 2), best = 0; float sum = 0, prev = 1; bool dip = false;
    for (int t = 1; t < hi; ++t) {
      float d = 0; for (int i = 0; i < N / 2; ++i) { float e = x[i] - x[i + t]; d += e * e; }
      sum += d; float c = sum > 0 ? d * t / sum : 1;
      if (t > lo) { if (dip && c > prev) { best = t - 1; break; } if (c < 0.15f) dip = true; }
      prev = c;
    }
    target = 1; if (best == 0) return;
    float note = 69 + 12 * std::log2 (float (sr / best) / 440.0f), bestNote = note, dist = 99;
    static const int masks[] = { 0xfff, 0xab5, 0x5ad }; // chromatic, major, minor
    for (int n = int (note) - 2; n <= int (note) + 3; ++n)
      if ((masks[scale] >> (((n - key) % 12 + 12) % 12)) & 1)
        if (std::abs (n - note) < dist) { dist = std::abs (n - note); bestNote = float (n); }
    target = std::pow (2.0f, (bestNote - note) / 12.0f);
  }
  float process (float in, float speed, int key, int scale) {
    hist[h] = in; h = (h + 1) % N; if (h % 512 == 0) detect (key, scale);
    ratio += (target - ratio) * (0.0005f + speed * speed * 0.02f);
    return shift (in);
  }
  float shift (float in) {
    ring[w] = in; const float win = 1024;
    phase += (1 - ratio) / win; phase -= std::floor (phase);
    float out = 0;
    for (int k = 0; k < 2; ++k) {
      float p = std::fmod (phase + 0.5f * k, 1.0f), pos = w - p * win - 2 + R;
      int i = int (pos); float f = pos - i;
      out += (ring[i % R] * (1 - f) + ring[(i + 1) % R] * f) * std::pow (std::sin (MathConstants<float>::pi * p), 2.0f);
    }
    w = (w + 1) % R; return out;
  }
};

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
    if (on (Pitch)) for (int i = 0; i < n; ++i) l[i] = r[i] = tune.process (l[i], a (Pitch), p.key, p.scale);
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

using Audio = std::shared_ptr<AudioBuffer<float>>;
struct Clip { Audio audio; int64 start = 0, offset = 0, length = 0; };
struct Track { Params params; Chain chain { params }; std::vector<Clip> clips; std::atomic<float> gain { 0.8f }, pan { 0 }; std::atomic<bool> mute { false }, solo { false }; };

static Audio resample (const AudioBuffer<float>& in, double from, double to) {
  int n = int (in.getNumSamples() * to / from);
  auto out = std::make_shared<AudioBuffer<float>> (2, n); out->clear();
  for (int ch = 0; ch < 2; ++ch) {
    LagrangeInterpolator li;
    li.process (from / to, in.getReadPointer (jmin (ch, in.getNumChannels() - 1)), out->getWritePointer (ch), n, in.getNumSamples(), 0);
  }
  return out;
}

struct App : AudioAppComponent, Timer {
  std::vector<std::unique_ptr<Track>> tracks; CriticalSection lock; std::unique_ptr<FileChooser> chooser;
  AudioBuffer<float> take, tmp { 2, 512 }, input { 1, 512 };
  std::atomic<bool> playing { false }, recording { false }, mon { false }, click { false };
  std::atomic<int64> pos { 0 }; int64 recStart = 0; int recLen = 0, recTrack = 0, latency = 0;
  double rate = 0, bpm = 120, scroll = 0; int sel = 0, selClip = -1, drag = 0; int64 grab = 0; Clip before;
  static constexpr int head = 190, rowH = 48, rulerY = 76; double pps = 60;

  TextButton bAdd { "+ Track" }, bImport { "Import" }, bPlay { "Play/Stop" }, bRec { "Record" }, bSplit { "Split (S)" }, bDel { "Delete" },
    bOpen { "Open" }, bSave { "Save" }, bExp { "Export" }, bIo { "Audio" };
  ToggleButton tMon { "Monitor" }, tClick { "Metronome" }, mute { "Mute" }, solo { "Solo" }, toggles[NumFx];
  Slider tempo, gain, pan, knobs[NumFx]; ComboBox key, scale, preset; Component panel; TextButton bUndo { "Undo" }, bRedo { "Redo" }, bDup { "Duplicate (D)" }, bDrop { "- Track" }; ToggleButton tSnap { "Snap" };
  using State = std::vector<std::vector<Clip>>; std::vector<State> undos, redos;
  State snapshot() { State s; for (auto& t : tracks) s.push_back (t->clips); return s; }
  void mark() { undos.push_back (snapshot()); redos.clear(); if (undos.size() > 100) undos.erase (undos.begin()); }
  void step (std::vector<State>& from, std::vector<State>& to) {
    if (from.empty() || recording) return; const ScopedLock sl (lock); to.push_back (snapshot()); auto s = from.back(); from.pop_back();
    for (size_t i = 0; i < jmin (s.size(), tracks.size()); ++i) tracks[i]->clips = s[i]; selClip = -1; repaint(); }
  int64 snap (int64 s) const { if (! tSnap.getToggleState()) return s; double beat = rate * 60 / bpm; return int64 (std::round (s / beat) * beat); }
  void duplicate() { if (selClip < 0) return; const ScopedLock sl (lock); mark(); Clip c = cur().clips[(size_t) selClip]; c.start += c.length; cur().clips.push_back (c); selClip = (int) cur().clips.size() - 1; }
  void dropTrack() { if (tracks.size() < 2 || recording) return; const ScopedLock sl (lock); tracks.erase (tracks.begin() + sel); undos.clear(); redos.clear(); select (jmax (0, sel - 1)); }
  // each preset: { effect, amount } pairs
  void applyPreset (int id) {
    static const std::vector<std::pair<Fx, float>> list[] = {
      { { High, 0.75f }, { Mid, 0.6f } }, { { Echo, 0.4f } }, { { Comp, 0.7f }, { Low, 0.65f } }, { { Verb, 0.35f } },
      { { Comp, 0.6f }, { Limit, 0.4f } }, { { Drive, 0.4f } }, { { Drive, 0.15f }, { High, 0.4f }, { Low, 0.6f } },
      { { Pitch, 1.0f }, { Comp, 0.5f }, { DeEss, 0.5f }, { Verb, 0.3f } }, { { Amp, 0.8f }, { Gate, 0.4f } } };
    if (id < 1) return; auto& q = cur().params; for (auto& on : q.on) on = false;
    for (auto& [f, v] : list[id - 1]) { q.amt[f] = v; q.on[f] = true; } select (sel); }

  App() {
    for (auto* c : std::initializer_list<Component*> { &bAdd, &bImport, &bPlay, &bRec, &bSplit, &bDel, &bOpen, &bSave, &bExp, &bIo, &bUndo, &bRedo, &bDup, &bDrop, &tSnap, &tMon, &tClick, &tempo, &panel }) addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Component*> { &mute, &solo, &gain, &pan, &key, &scale, &preset }) panel.addAndMakeVisible (c);
    for (int i = 0; i < NumFx; ++i) {
      panel.addAndMakeVisible (toggles[i]); panel.addAndMakeVisible (knobs[i]); toggles[i].setButtonText (names[i]); knobs[i].setRange (0, 1, 0.01);
      knobs[i].setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
      toggles[i].onClick = [this, i] { cur().params.on[i] = toggles[i].getToggleState(); };
      knobs[i].onValueChange = [this, i] { cur().params.amt[i] = (float) knobs[i].getValue(); };
    }
    tempo.setRange (40, 240, 1); tempo.setValue (bpm); tempo.setTextValueSuffix (" bpm"); tempo.setSliderStyle (Slider::IncDecButtons);
    tempo.onValueChange = [this] { const ScopedLock sl (lock); bpm = tempo.getValue(); };
    gain.setRange (0, 1.5, 0.01); pan.setRange (-1, 1, 0.01);
    gain.onValueChange = [this] { cur().gain = (float) gain.getValue(); };
    pan.onValueChange = [this] { cur().pan = (float) pan.getValue(); };
    mute.onClick = [this] { cur().mute = mute.getToggleState(); };
    solo.onClick = [this] { cur().solo = solo.getToggleState(); };
    key.addItemList ({ "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }, 1); scale.addItemList ({ "Chromatic","Major","Minor" }, 1);
    key.onChange = [this] { cur().params.key = key.getSelectedId() - 1; };
    scale.onChange = [this] { cur().params.scale = scale.getSelectedId() - 1; };
    tMon.onClick = [this] { mon = tMon.getToggleState(); }; tClick.onClick = [this] { click = tClick.getToggleState(); };
    preset.addItemList ({ "Brighter", "Echo", "Punchy", "Room", "Leveller", "Dirty", "Toasty", "Vocal chain", "Guitar rig" }, 1);
    preset.setTextWhenNothingSelected ("Preset"); preset.onChange = [this] { applyPreset (preset.getSelectedId()); };
    bUndo.onClick = [this] { step (undos, redos); }; bRedo.onClick = [this] { step (redos, undos); };
    bDup.onClick = [this] { duplicate(); }; bDrop.onClick = [this] { dropTrack(); };
    bAdd.onClick = [this] { addTrack(); };
    bPlay.onClick = [this] { if (recording) stopRec(); playing = ! playing; };
    bRec.onClick = [this] { if (recording) { stopRec(); playing = false; return; }
      const ScopedLock sl (lock); recTrack = sel; recStart = pos; recLen = 0; recording = true; playing = true; };
    bSplit.onClick = [this] { split(); }; bDel.onClick = [this] { erase(); };
    bImport.onClick = [this] { pick ("*.wav;*.mp3;*.flac;*.ogg;*.aiff", false, [this] (File f) { import (f); }); };
    bOpen.onClick = [this] { pick ("*.openlab", false, [this] (File f) { load (f); }); };
    bSave.onClick = [this] { pick ("*.openlab", true, [this] (File f) { save (f.withFileExtension ("openlab")); }); };
    bExp.onClick = [this] { pick ("*.wav", true, [this] (File f) { exportMix (f.withFileExtension ("wav")); }); };
    bIo.onClick = [this] { auto* s = new AudioDeviceSelectorComponent (deviceManager, 1, 2, 2, 2, false, false, false, false);
      s->setSize (500, 400); DialogWindow::LaunchOptions o; o.content.setOwned (s); o.dialogTitle = "Audio"; o.launchAsync(); };
    for (auto* c : getChildren()) c->setWantsKeyboardFocus (false);
    setWantsKeyboardFocus (true); addTrack(); setSize (1200, 740); setAudioChannels (1, 2); startTimerHz (30);
  }
  ~App() override { shutdownAudio(); }
  Track& cur() { return *tracks[(size_t) sel]; }
  void addTrack() {
    const ScopedLock sl (lock); tracks.push_back (std::make_unique<Track>());
    if (rate > 0) tracks.back()->chain.prepare (rate, 512);
    select ((int) tracks.size() - 1);
  }
  void select (int i) {
    sel = i; selClip = -1; auto& t = cur();
    for (int f = 0; f < NumFx; ++f) { toggles[f].setToggleState (t.params.on[f], dontSendNotification); knobs[f].setValue (t.params.amt[f], dontSendNotification); }
    gain.setValue (t.gain, dontSendNotification); pan.setValue (t.pan, dontSendNotification);
    mute.setToggleState (t.mute, dontSendNotification); solo.setToggleState (t.solo, dontSendNotification);
    key.setSelectedId (t.params.key + 1, dontSendNotification); scale.setSelectedId (t.params.scale + 1, dontSendNotification); repaint();
  }

  void prepareToPlay (int, double sr) override {
    const ScopedLock sl (lock);
    if (rate > 0 && rate != sr) {
      for (auto& t : tracks) for (auto& c : t->clips) { double k = sr / rate; c.audio = resample (*c.audio, rate, sr);
        c.start = int64 (c.start * k); c.offset = int64 (c.offset * k); c.length = jmin (int64 (c.length * k), c.audio->getNumSamples() - c.offset); }
      pos = 0; recording = false; undos.clear(); redos.clear();
    }
    rate = sr; take.setSize (1, int (sr * 600));
    if (auto* d = deviceManager.getCurrentAudioDevice()) latency = d->getInputLatencyInSamples() + d->getOutputLatencyInSamples();
    for (auto& t : tracks) t->chain.prepare (sr, 512);
  }
  void releaseResources() override {}

  // mixes n <= 512 samples at timeline position p into out
  void mix (AudioBuffer<float>& out, int start, int n, int64 p, bool run, const float* live) {
    bool anySolo = false; for (auto& t : tracks) anySolo |= t->solo.load();
    for (size_t i = 0; i < tracks.size(); ++i) {
      auto& t = *tracks[i]; AudioBuffer<float> b (tmp.getArrayOfWritePointers(), 2, n); b.clear();
      if (run && ! (recording && (int) i == recTrack)) for (auto& c : t.clips) {
        int64 from = jmax (p, c.start), to = jmin (p + n, c.start + c.length);
        if (to > from) for (int ch = 0; ch < 2; ++ch) b.addFrom (ch, int (from - p), *c.audio, ch, int (c.offset + from - c.start), int (to - from));
      }
      if (live != nullptr && (int) i == sel) for (int ch = 0; ch < 2; ++ch) b.addFrom (ch, 0, live, n);
      t.params.bpm = (float) bpm; t.chain.process (b);
      if (t.mute || (anySolo && ! t.solo)) continue;
      out.addFrom (0, start, b, 0, 0, n, t.gain * jmin (1.0f, 1 - t.pan));
      out.addFrom (1, start, b, 1, 0, n, t.gain * jmin (1.0f, 1 + t.pan));
    }
  }
  void getNextAudioBlock (const AudioSourceChannelInfo& info) override {
    const ScopedTryLock sl (lock); auto& out = *info.buffer;
    if (! sl.isLocked() || out.getNumChannels() < 2) { info.clearActiveBufferRegion(); return; }
    for (int done = 0; done < info.numSamples;) {
      int n = jmin (512, info.numSamples - done), at = info.startSample + done; int64 p = pos;
      input.copyFrom (0, 0, out, 0, at, n); out.clear (at, n);
      if (recording) { int c = jmin (n, take.getNumSamples() - recLen); take.copyFrom (0, recLen, input, 0, 0, c); recLen += c; }
      bool run = playing;
      mix (out, at, n, p, run, mon ? input.getReadPointer (0) : nullptr);
      if (run) {
        double beat = rate * 60 / bpm;
        if (click) for (int i = 0; i < n; ++i) { double x = std::fmod (double (p + i), beat);
          if (x < rate * 0.02) { float v = 0.3f * (float) std::sin (x / rate * MathConstants<double>::twoPi * 1500);
            out.addSample (0, at + i, v); out.addSample (1, at + i, v); } }
        pos += n;
      }
      done += n;
    }
  }
  void stopRec() {
    const ScopedLock sl (lock); recording = false; int skip = jmin (latency, recLen), len = recLen - skip;
    if (len <= 0) return; mark();
    auto a = std::make_shared<AudioBuffer<float>> (2, len);
    for (int ch = 0; ch < 2; ++ch) a->copyFrom (ch, 0, take, 0, skip, len);
    tracks[(size_t) recTrack]->clips.push_back ({ a, recStart, 0, len });
  }
  void split() {
    const ScopedLock sl (lock); if (selClip < 0) return; auto& v = cur().clips; Clip c = v[(size_t) selClip]; int64 cut = pos - c.start;
    if (cut <= 0 || cut >= c.length) return; mark();
    v[(size_t) selClip].length = cut; v.push_back ({ c.audio, c.start + cut, c.offset + cut, c.length - cut }); repaint();
  }
  void erase() { const ScopedLock sl (lock); if (selClip >= 0) mark(); if (selClip >= 0) cur().clips.erase (cur().clips.begin() + selClip); selClip = -1; repaint(); }
  bool keyPressed (const KeyPress& k) override {
    if (k.getModifiers().isCommandDown()) { if (k.getKeyCode() == 'Z') bUndo.onClick(); else if (k.getKeyCode() == 'Y') bRedo.onClick(); else return false; return true; }
    if (k.getKeyCode() == 'D') duplicate(); else if (k == KeyPress::spaceKey) bPlay.onClick(); else if (k.getKeyCode() == 'S') split();
    else if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) erase(); else if (k.getKeyCode() == 'R') bRec.onClick(); else return false;
    return true;
  }

  int64 toSample (int x) const { return jmax ((int64) 0, int64 (((x - head) / pps + scroll) * rate)); }
  int toX (int64 s) const { return head + int ((s / rate - scroll) * pps); }
  void mouseDown (const MouseEvent& e) override {
    grabKeyboardFocus(); if (e.y < rulerY || rate <= 0) return;
    int row = (e.y - rulerY - 20) / rowH;
    if (e.y >= rulerY + 20 && row < (int) tracks.size()) select (row);
    drag = 0; if (e.x < head) return;
    if (e.y >= rulerY + 20 && row < (int) tracks.size()) {
      auto& v = cur().clips;
      for (int i = (int) v.size(); --i >= 0;) { auto& c = v[(size_t) i]; int l = toX (c.start), r = toX (c.start + c.length);
        if (e.x >= l && e.x <= r) { mark(); selClip = i; before = c; grab = toSample (e.x); drag = e.x - l < 7 ? 2 : r - e.x < 7 ? 3 : 1; return; } }
    }
    if (! recording) pos = snap (toSample (e.x));
  }
  void mouseDrag (const MouseEvent& e) override {
    if (drag == 0 || selClip < 0) return; const ScopedLock sl (lock); auto& c = cur().clips[(size_t) selClip]; int64 d = toSample (e.x) - grab;
    if (drag == 1) c.start = jmax ((int64) 0, snap (before.start + d));
    if (drag == 2) { d = jlimit (-jmin (before.offset, before.start), before.length - 1, d); c.start = before.start + d; c.offset = before.offset + d; c.length = before.length - d; }
    if (drag == 3) c.length = jlimit ((int64) 1, c.audio->getNumSamples() - c.offset, before.length + d);
    repaint();
  }
  void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { if (e.mods.isCommandDown()) pps = jlimit (10.0, 600.0, pps * (w.deltaY > 0 ? 1.2 : 1 / 1.2)); else scroll = jmax (0.0, scroll - (w.deltaX + w.deltaY) * 5); repaint(); }
  void timerCallback() override { bRec.setButtonText (recording ? "Stop rec" : "Record"); repaint (0, rulerY, getWidth(), getHeight() - rulerY); }
  void paint (Graphics& g) override {
    g.fillAll (Colour (0xff15161a)); if (rate <= 0) return;
    int bottom = rulerY + 20 + rowH * (int) tracks.size(); double bar = 240.0 / bpm;
    for (int i = int (scroll / bar); ; ++i) { int x = head + int ((i * bar - scroll) * pps); if (x > getWidth()) break; if (x < head) continue;
      g.setColour (Colours::grey); g.drawText (String (i + 1), x + 3, rulerY, 40, 18, Justification::left);
      g.setColour (Colours::white.withAlpha (0.12f)); g.drawVerticalLine (x, (float) rulerY, (float) bottom); }
    for (int i = 0; i < (int) tracks.size(); ++i) {
      int y = rulerY + 20 + i * rowH; auto& t = *tracks[(size_t) i];
      g.setColour (i == sel ? Colour (0xff2b4a6f) : Colour (0xff22242b)); g.fillRect (0, y + 1, head - 4, rowH - 2);
      g.setColour (Colours::white); g.drawText ("Track " + String (i + 1) + (t.mute ? "  [M]" : "") + (t.solo ? "  [S]" : ""), 10, y, head - 14, rowH, Justification::centredLeft);
      Graphics::ScopedSaveState state (g); g.reduceClipRegion (head, y, getWidth() - head, rowH);
      for (int k = 0; k < (int) t.clips.size(); ++k) { auto& c = t.clips[(size_t) k]; int l = toX (c.start), r = toX (c.start + c.length);
        g.setColour (i == sel && k == selClip ? Colour (0xff3d85d8) : Colour (0xff2f5f96)); g.fillRoundedRectangle ((float) l, y + 3.0f, (float) (r - l), rowH - 6.0f, 4);
        g.setColour (Colours::white);
        for (int x = jmax (l, head); x < jmin (r, getWidth()); ++x) {
          int64 s = c.offset + jmax ((int64) 0, toSample (x) - c.start); int n = (int) jmin (int64 (rate / pps), c.audio->getNumSamples() - s);
          if (n <= 0) continue; auto m = c.audio->findMinMax (0, (int) s, n); float mid = y + rowH * 0.5f, h = rowH * 0.42f;
          g.drawVerticalLine (x, mid - jmin (1.0f, m.getEnd()) * h, mid - jmax (-1.0f, m.getStart()) * h + 1); } }
    }
    int px = toX (pos); g.setColour (Colours::red); if (px >= head) g.drawVerticalLine (px, (float) rulerY, (float) bottom);
  }
  void resized() override {
    auto a = getLocalBounds().reduced (6); auto t1 = a.removeFromTop (32), t2 = a.removeFromTop (32);
    for (auto* c : { &bAdd, &bImport, &bPlay, &bRec, &bSplit, &bDel, &bOpen, &bSave, &bExp, &bIo }) c->setBounds (t1.removeFromLeft (100).reduced (2));
    tMon.setBounds (t2.removeFromLeft (100)); tClick.setBounds (t2.removeFromLeft (120)); tempo.setBounds (t2.removeFromLeft (160)); tSnap.setBounds (t2.removeFromLeft (80));
    for (auto* c : { &bUndo, &bRedo, &bDup, &bDrop }) c->setBounds (t2.removeFromLeft (110).reduced (2));
    panel.setBounds (a.removeFromBottom (230));
    auto p = panel.getLocalBounds(); auto top = p.removeFromTop (30);
    mute.setBounds (top.removeFromLeft (80)); solo.setBounds (top.removeFromLeft (80)); gain.setBounds (top.removeFromLeft (260));
    pan.setBounds (top.removeFromLeft (220)); key.setBounds (top.removeFromLeft (80)); scale.setBounds (top.removeFromLeft (110)); preset.setBounds (top.removeFromLeft (130));
    for (int i = 0; i < NumFx; ++i) { Rectangle<int> r ((i / 6) * p.getWidth() / 5, p.getY() + (i % 6) * 32, p.getWidth() / 5, 30);
      toggles[i].setBounds (r.removeFromLeft (115)); knobs[i].setBounds (r); }
  }

  void pick (const String& pattern, bool saving, std::function<void (File)> done) {
    playing = false; if (recording) stopRec();
    chooser = std::make_unique<FileChooser> ("OpenLab", File(), pattern);
    chooser->launchAsync (saving ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
      : FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
      [done] (const FileChooser& fc) { if (fc.getResult() != File()) done (fc.getResult()); });
  }
  Audio readAudio (const File& f) {
    AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) return nullptr;
    AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples); r->read (&b, 0, b.getNumSamples(), 0, true, true);
    return resample (b, r->sampleRate, rate);
  }
  void writeWav (const File& f, const AudioBuffer<float>& b) {
    f.deleteFile(); auto s = f.createOutputStream(); if (s == nullptr) return;
    std::unique_ptr<AudioFormatWriter> w (WavAudioFormat().createWriterFor (s.get(), rate, 2, 24, {}, 0));
    if (w == nullptr) return; s.release(); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
  }
  void import (const File& f) { if (auto a = readAudio (f)) { const ScopedLock sl (lock); cur().clips.push_back ({ a, pos, 0, a->getNumSamples() }); } }
  void save (const File& f) {
    XmlElement x ("openlab"); x.setAttribute ("bpm", bpm);
    auto dir = f.getSiblingFile (f.getFileNameWithoutExtension() + "_audio"); dir.createDirectory(); int n = 0;
    for (auto& t : tracks) {
      auto* e = x.createNewChildElement ("track");
      e->setAttribute ("gain", t->gain.load()); e->setAttribute ("pan", t->pan.load()); e->setAttribute ("mute", (int) t->mute.load()); e->setAttribute ("solo", (int) t->solo.load());
      e->setAttribute ("key", t->params.key.load()); e->setAttribute ("scale", t->params.scale.load());
      for (int i = 0; i < NumFx; ++i) { e->setAttribute ("on" + String (i), (int) t->params.on[i].load()); e->setAttribute ("fx" + String (i), t->params.amt[i].load()); }
      for (auto& c : t->clips) {
        auto wav = dir.getNonexistentChildFile ("clip" + String (++n), ".wav");
        AudioBuffer<float> part (2, (int) c.length); for (int ch = 0; ch < 2; ++ch) part.copyFrom (ch, 0, *c.audio, ch, (int) c.offset, (int) c.length);
        writeWav (wav, part);
        auto* ce = e->createNewChildElement ("clip"); ce->setAttribute ("file", wav.getFileName()); ce->setAttribute ("start", c.start / rate);
      }
    }
    x.writeTo (f);
  }
  void load (const File& f) {
    auto x = parseXML (f); if (x == nullptr || ! x->hasTagName ("openlab")) return;
    const ScopedLock sl (lock); tracks.clear(); undos.clear(); redos.clear(); pos = 0; tempo.setValue (x->getDoubleAttribute ("bpm", 120));
    auto dir = f.getSiblingFile (f.getFileNameWithoutExtension() + "_audio");
    for (auto* e : x->getChildIterator()) {
      addTrack(); auto& t = cur();
      t.gain = (float) e->getDoubleAttribute ("gain", 0.8); t.pan = (float) e->getDoubleAttribute ("pan"); t.mute = e->getBoolAttribute ("mute"); t.solo = e->getBoolAttribute ("solo");
      t.params.key = e->getIntAttribute ("key"); t.params.scale = e->getIntAttribute ("scale");
      for (int i = 0; i < NumFx; ++i) { t.params.on[i] = e->getBoolAttribute ("on" + String (i)); t.params.amt[i] = (float) e->getDoubleAttribute ("fx" + String (i), 0.5); }
      for (auto* ce : e->getChildIterator()) if (auto a = readAudio (dir.getChildFile (ce->getStringAttribute ("file"))))
        t.clips.push_back ({ a, int64 (ce->getDoubleAttribute ("start") * rate), 0, a->getNumSamples() });
    }
    if (tracks.empty()) addTrack(); select (0);
  }
  void exportMix (const File& f) {
    const ScopedLock sl (lock); int64 end = 0;
    for (auto& t : tracks) { t->chain.prepare (rate, 512); for (auto& c : t->clips) end = jmax (end, c.start + c.length); }
    if (end == 0) return;
    AudioBuffer<float> out (2, int (end + int64 (rate * 2))); out.clear();
    for (int i = 0; i < out.getNumSamples(); i += 512) mix (out, i, jmin (512, out.getNumSamples() - i), i, true, nullptr);
    writeWav (f, out);
    for (auto& t : tracks) t->chain.prepare (rate, 512);
  }
};

struct Window : DocumentWindow {
  Window() : DocumentWindow ("OpenLab 0.3 beta", Colours::black, allButtons) {
    setUsingNativeTitleBar (true); setContentOwned (new App(), true); setResizable (true, false);
    centreWithSize (getWidth(), getHeight()); setVisible (true); }
  void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
};
struct OpenLab : JUCEApplication {
  std::unique_ptr<Window> window;
  const String getApplicationName() override { return "OpenLab"; }
  const String getApplicationVersion() override { return "0.3.0-beta"; }
  void initialise (const String&) override { window = std::make_unique<Window>(); }
  void shutdown() override { window = nullptr; }
};
START_JUCE_APPLICATION (OpenLab)
