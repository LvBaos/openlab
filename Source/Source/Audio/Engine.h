#pragma once
#include <JuceHeader.h>
#include "Effects.h"
#include "AudioFile.h"
using namespace juce;

using Audio = std::shared_ptr<AudioBuffer<float>>;
struct Clip { Audio audio; int64 start = 0, offset = 0, length = 0; String name; };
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

struct Engine : AudioAppComponent {
  std::vector<std::unique_ptr<Track>> tracks; CriticalSection lock; std::unique_ptr<FileChooser> chooser;
  AudioBuffer<float> take, tmp { 2, 512 }, input { 1, 512 };
  std::atomic<bool> playing { false }, recording { false }, mon { false }, click { false };
  std::atomic<int64> pos { 0 }; int64 recStart = 0; int recLen = 0, recTrack = 0, latency = 0;
  double rate = 0, bpm = 120, scroll = 0; int sel = 0, selClip = -1, drag = 0; int64 grab = 0; Clip before;
  std::atomic<bool> loopOn { false }; std::atomic<int64> loopStart { 0 }, loopEnd { 0 }; Clip clipboard;
  virtual void clipMenu() {}
  bool snapOn = false; String notes; std::atomic<float> master { 1.0f }, peak { 0 }; std::atomic<bool> keysOn { false };
  virtual void instrument (float*, int) {}
  virtual void select (int) = 0;
  using State = std::vector<std::vector<Clip>>; std::vector<State> undos, redos;
  State snapshot() { State s; for (auto& t : tracks) s.push_back (t->clips); return s; }
  void mark() { undos.push_back (snapshot()); redos.clear(); if (undos.size() > 100) undos.erase (undos.begin()); }
  void step (std::vector<State>& from, std::vector<State>& to) {
    if (from.empty() || recording) return; const ScopedLock sl (lock); to.push_back (snapshot()); auto s = from.back(); from.pop_back();
    for (size_t i = 0; i < jmin (s.size(), tracks.size()); ++i) tracks[i]->clips = s[i]; selClip = -1; repaint(); }
  int64 snap (int64 s) const { if (! snapOn) return s; double beat = rate * 60 / bpm; return int64 (std::round (s / beat) * beat); }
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

  Track& cur() { return *tracks[(size_t) sel]; }
  void addTrack() {
    const ScopedLock sl (lock); tracks.push_back (std::make_unique<Track>());
    if (rate > 0) tracks.back()->chain.prepare (rate, 512);
    select ((int) tracks.size() - 1);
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
      const bool looping = loopOn && playing && ! recording && p < loopEnd; if (looping) n = (int) jmin ((int64) n, loopEnd - p);
      input.copyFrom (0, 0, out, 0, at, n); out.clear (at, n);
      if (keysOn) { if (! mon) input.clear(); instrument (input.getWritePointer (0), n); }
      if (recording) { int c = jmin (n, take.getNumSamples() - recLen); take.copyFrom (0, recLen, input, 0, 0, c); recLen += c; }
      bool run = playing;
      mix (out, at, n, p, run, (mon || keysOn) ? input.getReadPointer (0) : nullptr);
      out.applyGain (at, n, master); peak = jmax (peak.load(), out.getMagnitude (at, n));
      if (run) {
        double beat = rate * 60 / bpm;
        if (click) for (int i = 0; i < n; ++i) { double x = std::fmod (double (p + i), beat);
          if (x < rate * 0.02) { float v = 0.3f * (float) std::sin (x / rate * MathConstants<double>::twoPi * 1500);
            out.addSample (0, at + i, v); out.addSample (1, at + i, v); } }
        pos += n; if (looping && pos >= loopEnd) pos = loopStart.load();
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
  void pick (const String& pattern, bool saving, std::function<void (File)> done) {
    playing = false; if (recording) stopRec();
    chooser = std::make_unique<FileChooser> ("OpenLab", File(), pattern);
    chooser->launchAsync (saving ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
      : FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
      [done] (const FileChooser& fc) { if (fc.getResult() != File()) done (fc.getResult()); });
  }
  Audio readAudio (const File& f) {
    AudioBuffer<float> b; double sr = 0;
    if (! decodeFile (f, b, sr)) return nullptr;
    return resample (b, sr, rate);
  }
  void writeWav (const File& f, const AudioBuffer<float>& b) {
    f.deleteFile(); auto s = f.createOutputStream(); if (s == nullptr) return;
    std::unique_ptr<AudioFormatWriter> w (WavAudioFormat().createWriterFor (s.get(), rate, 2, 24, {}, 0));
    if (w == nullptr) return; s.release(); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
  }
  void import (const File& f) { if (rate <= 0) return; if (auto a = readAudio (f)) { mark(); const ScopedLock sl (lock); cur().clips.push_back ({ a, pos, 0, a->getNumSamples() }); repaint(); }
    else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "OpenLab", "Cannot read this file"); }
  void save (const File& f) {
    XmlElement x ("openlab"); x.setAttribute ("bpm", bpm); x.setAttribute ("notes", notes); x.setAttribute ("master", master.load());
    auto dir = f.getSiblingFile (f.getFileNameWithoutExtension() + "_audio"); dir.createDirectory(); int n = 0;
    for (auto& t : tracks) {
      auto* e = x.createNewChildElement ("track");
      e->setAttribute ("gain", t->gain.load()); e->setAttribute ("pan", t->pan.load()); e->setAttribute ("mute", (int) t->mute.load()); e->setAttribute ("solo", (int) t->solo.load());
      e->setAttribute ("tune", t->params.custom.load()); e->setAttribute ("key", t->params.key.load()); e->setAttribute ("scale", t->params.scale.load());
      for (int i = 0; i < NumFx; ++i) { e->setAttribute ("on" + String (i), (int) t->params.on[i].load()); e->setAttribute ("fx" + String (i), t->params.amt[i].load()); }
      for (auto& c : t->clips) {
        auto wav = dir.getNonexistentChildFile ("clip" + String (++n), ".wav");
        AudioBuffer<float> part (2, (int) c.length); for (int ch = 0; ch < 2; ++ch) part.copyFrom (ch, 0, *c.audio, ch, (int) c.offset, (int) c.length);
        writeWav (wav, part);
        auto* ce = e->createNewChildElement ("clip"); ce->setAttribute ("file", wav.getFileName()); ce->setAttribute ("start", c.start / rate); ce->setAttribute ("name", c.name);
      }
    }
    x.writeTo (f);
  }
  void load (const File& f) {
    auto x = parseXML (f); if (x == nullptr || ! x->hasTagName ("openlab")) return;
    const ScopedLock sl (lock); tracks.clear(); undos.clear(); redos.clear(); pos = 0; bpm = x->getDoubleAttribute ("bpm", 120); notes = x->getStringAttribute ("notes"); master = (float) x->getDoubleAttribute ("master", 1.0);
    auto dir = f.getSiblingFile (f.getFileNameWithoutExtension() + "_audio");
    for (auto* e : x->getChildIterator()) {
      addTrack(); auto& t = cur();
      t.gain = (float) e->getDoubleAttribute ("gain", 0.8); t.pan = (float) e->getDoubleAttribute ("pan"); t.mute = e->getBoolAttribute ("mute"); t.solo = e->getBoolAttribute ("solo");
      t.params.custom = e->getIntAttribute ("tune", -1); t.params.key = e->getIntAttribute ("key"); t.params.scale = e->getIntAttribute ("scale");
      for (int i = 0; i < NumFx; ++i) { t.params.on[i] = e->getBoolAttribute ("on" + String (i)); t.params.amt[i] = (float) e->getDoubleAttribute ("fx" + String (i), 0.5); }
      for (auto* ce : e->getChildIterator()) if (auto a = readAudio (dir.getChildFile (ce->getStringAttribute ("file"))))
        t.clips.push_back ({ a, int64 (ce->getDoubleAttribute ("start") * rate), 0, a->getNumSamples(), ce->getStringAttribute ("name") });
    }
    if (tracks.empty()) addTrack(); select (0);
  }
  void exportMix (const File& f) {
    const ScopedLock sl (lock); int64 end = 0;
    for (auto& t : tracks) { t->chain.prepare (rate, 512); for (auto& c : t->clips) end = jmax (end, c.start + c.length); }
    if (end == 0) return;
    AudioBuffer<float> out (2, int (end + int64 (rate * 2))); out.clear();
    for (int i = 0; i < out.getNumSamples(); i += 512) mix (out, i, jmin (512, out.getNumSamples() - i), i, true, nullptr);
    out.applyGain (master); writeWav (f, out);
    for (auto& t : tracks) t->chain.prepare (rate, 512);
  }
};
