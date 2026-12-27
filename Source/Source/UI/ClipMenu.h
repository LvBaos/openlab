#pragma once
#include "../Audio/Engine.h"
using namespace juce;
// right-click menu for a region on the timeline
inline float guessTempo (const AudioBuffer<float>& a, int from, int len, double sr) {
  std::vector<float> on; float last = 0;
  for (int i = from; i + 512 <= from + len; i += 512) { float v = a.getRMSLevel (0, i, 512); on.push_back (jmax (0.0f, v - last)); last = v; }
  float best = 0, bpm = 0;
  for (int b = 70; b <= 180; ++b) { const double lag = 60.0 * sr / (b * 512.0); float sum = 0; int n = 0;
    for (size_t i = 0; i + (size_t) lag + 1 < on.size(); ++i, ++n) { size_t j = i + (size_t) lag; float f = float (lag - (size_t) lag); sum += on[i] * (on[j] * (1 - f) + on[j + 1] * f); }
    if (n > 0 && sum / n > best) { best = sum / n; bpm = (float) b; } }
  return bpm;
}
inline void clipAction (Engine& e, int id) {
  const ScopedLock sl (e.lock); if (e.rate <= 0 || e.recording) return;
  auto& v = e.cur().clips;
  if (id == 3) { if (e.clipboard.audio == nullptr) return; e.mark(); Clip c = e.clipboard; c.start = e.pos; v.push_back (c); e.selClip = (int) v.size() - 1; e.repaint(); return; }
  if (id == 16) { e.loopOn = false; e.repaint(); return; }
  if (e.selClip < 0 || e.selClip >= (int) v.size()) return;
  Clip& c = v[(size_t) e.selClip]; const int len = (int) c.length;
  if (id == 1) { e.clipboard = c; return; }
  if (id == 2) { e.clipboard = c; e.erase(); return; }
  if (id == 4) { e.erase(); return; }
  if (id == 5) { e.split(); return; }
  if (id == 6) { e.duplicate(); return; }
  if (id == 8) { e.loopStart = c.start; e.loopEnd = c.start + c.length; e.loopOn = true; e.pos = c.start; e.repaint(); return; }
  auto a = std::make_shared<AudioBuffer<float>> (2, len);
  for (int ch = 0; ch < 2; ++ch) a->copyFrom (ch, 0, *c.audio, ch, (int) c.offset, len);
  if (id == 7) {
    auto* w = new AlertWindow ("Rename region", "", MessageBoxIconType::NoIcon); w->addTextEditor ("n", c.name);
    w->addButton ("OK", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    const int track = e.sel, clip = e.selClip;
    w->enterModalState (true, ModalCallbackFunction::create ([&e, w, track, clip] (int ok) {
      const ScopedLock s2 (e.lock); if (ok && track < (int) e.tracks.size() && clip < (int) e.tracks[(size_t) track]->clips.size()) { e.mark(); e.tracks[(size_t) track]->clips[(size_t) clip].name = w->getTextEditorContents ("n"); e.repaint(); } }), true);
    return;
  }
  if (id == 9) { e.pick ("*.wav", true, [&e, a] (File f) { e.writeWav (f.withFileExtension ("wav"), *a); }); return; }
  if (id == 10) { const float t = guessTempo (*a, 0, len, e.rate);
    AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Get tempo", t > 0 ? "About " + String (t) + " BPM (may be half or double)" : String ("Region is too short")); return; }
  e.mark();
  if (id == 11) for (int ch = 0; ch < 2; ++ch) { auto* d = a->getWritePointer (ch); float env = 0, g = 1;
    for (int i = 0; i < len; ++i) { env = jmax (std::abs (d[i]), env * 0.999f); g += ((env < 0.02f ? 0.08f : 1.0f) - g) * 0.002f; d[i] *= g; } }
  if (id == 12) a->reverse (0, len);
  if (id == 13) { const float peak = a->getMagnitude (0, len); if (peak > 0.0001f) a->applyGain (0.98f / peak); }
  if (id == 14 || id == 15) { const double speed = id == 14 ? 0.8 : 1.25; a = resample (*a, e.rate * speed, e.rate);
    for (int ch = 0; ch < 2; ++ch) { AutoPitch s; s.ratio = float (1.0 / speed); auto* d = a->getWritePointer (ch); for (int i = 0; i < a->getNumSamples(); ++i) d[i] = s.shift (d[i]); } }
  c.audio = a; c.offset = 0; c.length = a->getNumSamples(); e.repaint();
}
inline void showClipMenu (Engine& e) {
  PopupMenu m, stretch; const bool has = e.selClip >= 0; bool inside = false;
  if (has) { auto& c = e.cur().clips[(size_t) e.selClip]; inside = e.pos > c.start && e.pos < c.start + c.length; }
  if (has) { m.addItem (2, "Cut   Ctrl+X"); m.addItem (1, "Copy   Ctrl+C"); }
  m.addItem (3, "Paste at playhead   Ctrl+V", e.clipboard.audio != nullptr);
  if (has) {
    m.addItem (4, "Delete"); m.addItem (6, "Duplicate   D"); m.addItem (5, "Slice at playhead   S", inside);
    m.addSeparator(); m.addItem (7, "Rename region"); m.addItem (8, "Set cycle to selection"); m.addItem (9, "Export region as WAV"); m.addItem (10, "Get tempo");
    m.addSeparator(); stretch.addItem (14, "Slower (0.8x)"); stretch.addItem (15, "Faster (1.25x)"); m.addSubMenu ("Stretch, keep pitch", stretch);
    m.addItem (11, "Denoise (gate)"); m.addItem (12, "Reverse region"); m.addItem (13, "Normalize");
  }
  if (e.loopOn) m.addItem (16, "Turn cycle off");
  m.showMenuAsync (PopupMenu::Options(), [&e] (int id) { if (id > 0) clipAction (e, id); });
}
