#include <JuceHeader.h>
using namespace juce;

enum Fx { Pitch, Gate, Comp, Low, Mid, High, Drive, Fuzz, Crush, Chorus, Flanger, Phaser, Trem, Delay, Verb, Wide, Vol, Limit, NumFx };
static const char* names[] = { "AutoPitch","Noise Gate","Compressor","EQ Low","EQ Mid","EQ High","Overdrive","Fuzz",
  "Bitcrusher","Chorus","Flanger","Phaser","Tremolo","Delay","Reverb","Stereo Wide","Gain","Limiter" };

struct Params { std::atomic<bool> on[NumFx] {}; std::atomic<float> amt[NumFx];
  std::atomic<int> key { 0 }, scale { 0 };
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
  Params& p; AutoPitch tune; dsp::NoiseGate<float> gate; dsp::Compressor<float> comp; Filter eq[3];
  dsp::Chorus<float> chorus, flanger; dsp::Phaser<float> phaser; dsp::Reverb verb; dsp::Limiter<float> limiter;
  dsp::DelayLine<float> delay { 192000 }; double sr = 48000, lfo = 0; float held[2] {}; int count = 0;
  Chain (Params& pp) : p (pp) {}
  void prepare (double rate, int block) {
    sr = tune.sr = rate; dsp::ProcessSpec s { rate, (uint32) block, 2 };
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
    if (on (Verb)) { Reverb::Parameters v; v.roomSize = 0.7f; v.wetLevel = a (Verb) * 0.5f; v.dryLevel = 0.8f; verb.setParameters (v); verb.process (c); }
    if (on (Wide)) for (int i = 0; i < n; ++i) { // Haas-free mid/side widening
      float m = (l[i] + r[i]) * 0.5f, s = (l[i] - r[i]) * (0.5f + a (Wide)); l[i] = m + s; r[i] = m - s; }
    if (on (Vol)) b.applyGain (Decibels::decibelsToGain (36 * a (Vol) - 18));
    if (on (Limit)) { limiter.setThreshold (-12 * a (Limit)); limiter.setRelease (80); limiter.process (c); }
  }
};

struct App : AudioAppComponent {
  Params params; Chain chain { params }; AudioBuffer<float> take; std::unique_ptr<FileChooser> chooser;
  std::atomic<int> mode { 0 }, len { 0 }, pos { 0 }; // 0 idle, 1 rec, 2 play
  double rate = 48000;
  TextButton rec { "Record" }, play { "Play" }, stop { "Stop" }, io { "Audio device" }, exp { "Export WAV" };
  ToggleButton monitor { "Monitoring (dung tai nghe)" }; ComboBox key, scale;
  ToggleButton toggles[NumFx]; Slider knobs[NumFx]; std::atomic<bool> mon { false };
  App() {
    for (auto* c : std::initializer_list<Component*> { &rec, &play, &stop, &io, &exp, &monitor, &key, &scale }) addAndMakeVisible (c);
    for (int i = 0; i < NumFx; ++i) {
      addAndMakeVisible (toggles[i]); addAndMakeVisible (knobs[i]);
      toggles[i].setButtonText (names[i]); toggles[i].onClick = [this, i] { params.on[i] = toggles[i].getToggleState(); };
      knobs[i].setRange (0, 1, 0.01); knobs[i].setValue (0.5); knobs[i].onValueChange = [this, i] { params.amt[i] = (float) knobs[i].getValue(); };
    }
    key.addItemList ({ "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }, 1); scale.addItemList ({ "Chromatic","Major","Minor" }, 1);
    key.setSelectedId (1); scale.setSelectedId (1);
    key.onChange = [this] { params.key = key.getSelectedId() - 1; };
    scale.onChange = [this] { params.scale = scale.getSelectedId() - 1; };
    monitor.onClick = [this] { mon = monitor.getToggleState(); };
    rec.onClick = [this] { mode = 0; pos = 0; len = 0; mode = 1; };
    play.onClick = [this] { pos = 0; mode = 2; };
    stop.onClick = [this] { mode = 0; };
    io.onClick = [this] {
      auto* s = new AudioDeviceSelectorComponent (deviceManager, 1, 2, 2, 2, false, false, false, false);
      s->setSize (500, 400); DialogWindow::LaunchOptions o; o.content.setOwned (s); o.dialogTitle = "Audio"; o.launchAsync(); };
    exp.onClick = [this] { save(); };
    setSize (760, 520); setAudioChannels (1, 2);
  }
  ~App() override { shutdownAudio(); }
  void prepareToPlay (int block, double sr) override {
    chain.prepare (sr, block);
    if (sr != rate || take.getNumSamples() == 0) { rate = sr; take.setSize (1, int (sr * 600)); len = 0; mode = 0; }
  }
  void releaseResources() override {}
  void getNextAudioBlock (const AudioSourceChannelInfo& info) override {
    AudioBuffer<float> b (info.buffer->getArrayOfWritePointers(), info.buffer->getNumChannels(), info.startSample, info.numSamples);
    if (b.getNumChannels() < 2) { b.clear(); return; }
    int m = mode, n = b.getNumSamples();
    if (m == 1) { int c = jmin (n, take.getNumSamples() - len.load()); take.copyFrom (0, len, b, 0, 0, c); len += c; }
    if (m == 2) {
      b.clear(); int c = jmax (0, jmin (n, len.load() - pos.load()));
      b.copyFrom (0, 0, take, 0, pos, c); pos += c; // keep running so reverb tails ring out
    } else if (! mon) b.clear();
    b.copyFrom (1, 0, b, 0, 0, n);
    chain.process (b);
  }
  void save() {
    mode = 0; chooser = std::make_unique<FileChooser> ("Export", File(), "*.wav");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this] (const FileChooser& fc) {
      auto f = fc.getResult(); if (f == File() || len == 0) return;
      f = f.withFileExtension ("wav"); f.deleteFile();
      auto stream = f.createOutputStream(); if (stream == nullptr) return;
      std::unique_ptr<AudioFormatWriter> w (WavAudioFormat().createWriterFor (stream.get(), rate, 2, 24, {}, 0));
      if (w == nullptr) return; stream.release();
      Chain offline (params); offline.prepare (rate, 512); AudioBuffer<float> b (2, 512);
      for (int i = 0, total = len + int (rate * 2); i < total; i += 512) {
        b.clear(); int c = jmax (0, jmin (512, len.load() - i));
        if (c > 0) { b.copyFrom (0, 0, take, 0, i, c); b.copyFrom (1, 0, take, 0, i, c); }
        offline.process (b); w->writeFromAudioSampleBuffer (b, 0, 512);
      }
    });
  }
  void paint (Graphics& g) override { g.fillAll (Colour (0xff15161a)); }
  void resized() override {
    auto a = getLocalBounds().reduced (10); auto top = a.removeFromTop (32);
    for (auto* c : { &rec, &play, &stop, &io, &exp }) c->setBounds (top.removeFromLeft (110).reduced (2));
    auto row = a.removeFromTop (32); monitor.setBounds (row.removeFromLeft (260));
    key.setBounds (row.removeFromLeft (90).reduced (2)); scale.setBounds (row.removeFromLeft (140).reduced (2));
    int h = a.getHeight() / NumFx;
    for (int i = 0; i < NumFx; ++i) { auto r = a.removeFromTop (h); toggles[i].setBounds (r.removeFromLeft (160)); knobs[i].setBounds (r); }
  }
};

struct Window : DocumentWindow {
  Window() : DocumentWindow ("OpenLab 0.1 beta", Colours::black, allButtons) {
    setUsingNativeTitleBar (true); setContentOwned (new App(), true); setResizable (true, false);
    centreWithSize (getWidth(), getHeight()); setVisible (true); }
  void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
};
struct OpenLab : JUCEApplication {
  std::unique_ptr<Window> window;
  const String getApplicationName() override { return "OpenLab"; }
  const String getApplicationVersion() override { return "0.1.0-beta"; }
  void initialise (const String&) override { window = std::make_unique<Window>(); }
  void shutdown() override { window = nullptr; }
};
START_JUCE_APPLICATION (OpenLab)
