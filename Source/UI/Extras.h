#pragma once
#include "../Audio/Engine.h"
using namespace juce;
// edits the selected clip; every edit makes a new buffer so Undo works
struct EditPanel : Component {
  Engine& e; TextButton b[6]; Slider speed, semi;
  EditPanel (Engine& en) : e (en) {
    const char* n[] = { "Reverse", "Louder", "Quieter", "Fade in/out", "Apply speed", "Apply pitch" };
    for (int i = 0; i < 6; ++i) { addAndMakeVisible (b[i]); b[i].setButtonText (n[i]); b[i].onClick = [this, i] { apply (i); }; }
    for (auto* s : { &speed, &semi }) { addAndMakeVisible (s); s->setSliderStyle (Slider::LinearBar); }
    speed.setRange (0.5, 2.0, 0.01); speed.setValue (1); speed.setTextValueSuffix (" x speed"); semi.setRange (-12, 12, 1); semi.setValue (0); semi.setTextValueSuffix (" semitones");
  }
  void apply (int what) {
    const ScopedLock sl (e.lock); if (e.selClip < 0 || e.rate <= 0) return; e.mark();
    auto& c = e.cur().clips[(size_t) e.selClip]; const int len = (int) c.length;
    auto a = std::make_shared<AudioBuffer<float>> (2, len);
    for (int ch = 0; ch < 2; ++ch) a->copyFrom (ch, 0, *c.audio, ch, (int) c.offset, len);
    if (what == 0) a->reverse (0, len);
    if (what == 1) a->applyGain (1.25f);
    if (what == 2) a->applyGain (0.8f);
    if (what == 3) { int f = jmin (len / 2, int (e.rate * 0.5)); a->applyGainRamp (0, f, 0, 1); a->applyGainRamp (len - f, f, 1, 0); }
    if (what == 4) a = resample (*a, e.rate * speed.getValue(), e.rate);
    if (what == 5) for (int ch = 0; ch < 2; ++ch) { AutoPitch s; s.ratio = (float) std::pow (2.0, semi.getValue() / 12); auto* d = a->getWritePointer (ch); for (int i = 0; i < len; ++i) d[i] = s.shift (d[i]); }
    c.audio = a; c.offset = 0; c.length = a->getNumSamples(); e.repaint();
  }
  void paint (Graphics& g) override { g.setColour (Colours::grey); g.drawText ("Click a clip on the timeline, then edit it here", getLocalBounds().removeFromBottom (30), Justification::centred); }
  void resized() override {
    auto a = getLocalBounds().reduced (12); auto row = a.removeFromTop (40); for (int i = 0; i < 4; ++i) b[i].setBounds (row.removeFromLeft (120).reduced (4));
    row = a.removeFromTop (48); speed.setBounds (row.removeFromLeft (240).reduced (6)); b[4].setBounds (row.removeFromLeft (120).reduced (6));
    row = a.removeFromTop (48); semi.setBounds (row.removeFromLeft (240).reduced (6)); b[5].setBounds (row.removeFromLeft (120).reduced (6));
  }
};
// 16-step drum machine, renders two bars onto the selected track
struct DrumPanel : Component {
  Engine& e; TextButton step[3][16], add { "Add 2 bars at playhead" };
  DrumPanel (Engine& en) : e (en) {
    for (int r = 0; r < 3; ++r) for (int i = 0; i < 16; ++i) { auto& s = step[r][i]; addAndMakeVisible (s); s.setClickingTogglesState (true);
      s.setColour (TextButton::buttonOnColourId, Colour (0xff19c3a6));
      s.setToggleState (r == 0 ? i % 8 == 0 : r == 1 ? i % 8 == 4 : i % 2 == 0, dontSendNotification); }
    addAndMakeVisible (add); add.onClick = [this] { render(); };
  }
  void render() {
    if (e.rate <= 0 || e.recording) return; const double sr = e.rate, len = sr * 15 / e.bpm; Random rnd (1);
    auto a = std::make_shared<AudioBuffer<float>> (2, int (len * 32)); a->clear();
    for (int i = 0; i < 32; ++i) for (int r = 0; r < 3; ++r) if (step[r][i % 16].getToggleState()) {
      const int at = int (i * len), n = jmin (int (sr * (r == 2 ? 0.05 : 0.25)), a->getNumSamples() - at); double phase = 0;
      for (int k = 0; k < n; ++k) { double t = k / sr; float noise = rnd.nextFloat() * 2 - 1, v;
        if (r == 0) { phase += (45 + 110 * std::exp (-t * 30)) / sr; v = float (std::sin (phase * MathConstants<double>::twoPi) * std::exp (-t * 12)) * 0.8f; }
        else v = noise * (float) std::exp (-t * (r == 1 ? 18 : 90)) * (r == 1 ? 0.45f : 0.2f);
        for (int ch = 0; ch < 2; ++ch) a->addSample (ch, at + k, v); }
    }
    const ScopedLock sl (e.lock); e.mark(); e.cur().clips.push_back ({ a, e.pos, 0, a->getNumSamples() }); e.repaint();
  }
  void paint (Graphics& g) override { const char* n[] = { "Kick", "Snare", "Hat" }; g.setColour (Colours::white); for (int r = 0; r < 3; ++r) g.drawText (n[r], 12, 16 + r * 48, 60, 40, Justification::left); }
  void resized() override {
    const int w = jmin (48, (getWidth() - 90) / 16);
    for (int r = 0; r < 3; ++r) for (int i = 0; i < 16; ++i) step[r][i].setBounds (80 + i * w + (i / 4) * 4, 16 + r * 48, w - 4, 40);
    add.setBounds (80, 170, 220, 34);
  }
};
// on-screen / computer-keyboard synth; press Rec while this tab is open to record it
struct KeysPanel : Component {
  MidiKeyboardState state; MidiKeyboardComponent board { state, MidiKeyboardComponent::horizontalKeyboard }; ComboBox sound;
  float env[128] {}; double phase[128] {}; std::atomic<int> wave { 0 };
  KeysPanel() { addAndMakeVisible (board); addAndMakeVisible (sound); sound.addItemList ({ "Soft keys", "Saw lead", "Square bass" }, 1); sound.setSelectedId (1);
    sound.onChange = [this] { wave = sound.getSelectedId() - 1; }; }
  void render (float* out, int n, double sr) {
    for (int note = 0; note < 128; ++note) {
      const bool down = state.isNoteOn (1, note); if (! down && env[note] < 0.001f) continue;
      const int w = wave; const double inc = MidiMessage::getMidiNoteInHertz (note) * (w == 2 ? 0.5 : 1.0) / sr;
      for (int i = 0; i < n; ++i) { env[note] += ((down ? 1.0f : 0.0f) - env[note]) * (down ? 0.01f : 0.0008f);
        phase[note] += inc; phase[note] -= std::floor (phase[note]); const float p = (float) phase[note];
        const float v = w == 0 ? std::sin (p * MathConstants<float>::twoPi) : w == 1 ? (2 * p - 1) * 0.5f : (p < 0.5f ? 0.4f : -0.4f);
        out[i] += v * env[note] * 0.25f; }
    }
  }
  void resized() override { auto a = getLocalBounds().reduced (8); sound.setBounds (a.removeFromTop (30).removeFromLeft (180)); board.setBounds (a.withTrimmedTop (8)); }
};
