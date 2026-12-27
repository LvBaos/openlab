#pragma once
#include "../Audio/Engine.h"
using namespace juce;

struct Timeline : Engine {
  static constexpr int head = 200, rowH = 56, rulerY = 52; double pps = 60;
  int64 toSample (int x) const { return jmax ((int64) 0, int64 (((x - head) / pps + scroll) * rate)); }
  int toX (int64 s) const { return head + int ((s / rate - scroll) * pps); }
  void mouseDown (const MouseEvent& e) override {
    grabKeyboardFocus(); if (e.y < rulerY || rate <= 0) return;
    int row = (e.y - rulerY - 20) / rowH;
    if (e.y >= rulerY + 20 && row < (int) tracks.size()) select (row);
    drag = 0; if (e.x < head) { if (row >= 0 && row < (int) tracks.size()) { auto& t = cur();
      if (e.x >= 130 && e.x < 156) t.mute = ! t.mute.load(); else if (e.x >= 160 && e.x < 186) t.solo = ! t.solo.load(); } repaint(); return; }
    if (e.y >= rulerY + 20 && row < (int) tracks.size()) {
      auto& v = cur().clips;
      for (int i = (int) v.size(); --i >= 0;) { auto& c = v[(size_t) i]; int l = toX (c.start), r = toX (c.start + c.length);
        if (e.x >= l && e.x <= r) { if (e.mods.isPopupMenu()) { selClip = i; repaint(); clipMenu(); return; } mark(); selClip = i; before = c; grab = toSample (e.x); drag = e.x - l < 7 ? 2 : r - e.x < 7 ? 3 : 1; return; } }
    }
    if (! recording) pos = snap (toSample (e.x));
    if (e.mods.isPopupMenu()) { selClip = -1; clipMenu(); }
  }
  void mouseDrag (const MouseEvent& e) override {
    if (drag == 0 || selClip < 0) return; const ScopedLock sl (lock); auto& c = cur().clips[(size_t) selClip]; int64 d = toSample (e.x) - grab;
    if (drag == 1) c.start = jmax ((int64) 0, snap (before.start + d));
    if (drag == 2) { d = jlimit (-jmin (before.offset, before.start), before.length - 1, d); c.start = before.start + d; c.offset = before.offset + d; c.length = before.length - d; }
    if (drag == 3) c.length = jlimit ((int64) 1, c.audio->getNumSamples() - c.offset, before.length + d);
    repaint();
  }
  void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { if (e.mods.isCommandDown()) pps = jlimit (10.0, 600.0, pps * (w.deltaY > 0 ? 1.2 : 1 / 1.2)); else scroll = jmax (0.0, scroll - (w.deltaX + w.deltaY) * 5); repaint(); }
  void paint (Graphics& g) override {
    g.fillAll (Colour (0xff0b0c0f)); if (rate <= 0) return;
    int bottom = rulerY + 20 + rowH * (int) tracks.size(); double bar = 240.0 / bpm;
    for (int i = int (scroll / bar); ; ++i) { int x = head + int ((i * bar - scroll) * pps); if (x > getWidth()) break; if (x < head) continue;
      g.setColour (Colours::grey); g.drawText (String (i + 1), x + 3, rulerY, 40, 18, Justification::left);
      g.setColour (Colours::white.withAlpha (0.12f)); g.drawVerticalLine (x, (float) rulerY, (float) bottom); }
    if (loopOn) { g.setColour (Colour (0xffd8434e)); g.fillRect (jmax (head, toX (loopStart)), rulerY + 15, jmax (0, toX (loopEnd) - jmax (head, toX (loopStart))), 4); }
    for (int i = 0; i < (int) tracks.size(); ++i) {
      int y = rulerY + 20 + i * rowH; auto& t = *tracks[(size_t) i];
      g.setColour (i == sel ? Colour (0xff262b36) : Colour (0xff17181d)); g.fillRect (0, y + 1, head - 4, rowH - 2);
      g.setColour (Colours::white); g.drawText ("Track " + String (i + 1), 12, y, 110, rowH, Justification::centredLeft);
      for (int k = 0; k < 2; ++k) { Rectangle<int> r (130 + k * 30, y + 16, 26, 24); bool lit = k ? t.solo.load() : t.mute.load();
        g.setColour (lit ? Colour (0xff19c3a6) : Colour (0xff353842)); g.fillRoundedRectangle (r.toFloat(), 5); g.setColour (Colours::white); g.drawText (k ? "S" : "M", r, Justification::centred); }
      Graphics::ScopedSaveState state (g); g.reduceClipRegion (head, y, getWidth() - head, rowH);
      for (int k = 0; k < (int) t.clips.size(); ++k) { auto& c = t.clips[(size_t) k]; int l = toX (c.start), r = toX (c.start + c.length);
        g.setColour (i == sel && k == selClip ? Colour (0xffd9a21b) : Colour (0xff8a6a1c)); g.fillRoundedRectangle ((float) l, y + 3.0f, (float) (r - l), rowH - 6.0f, 4);
        g.setColour (Colours::white); g.drawText (c.name, l + 6, y + 4, jmax (0, r - l - 12), 14, Justification::left);
        for (int x = jmax (l, head); x < jmin (r, getWidth()); ++x) {
          int64 s = c.offset + jmax ((int64) 0, toSample (x) - c.start); int n = (int) jmin (int64 (rate / pps), c.audio->getNumSamples() - s);
          if (n <= 0) continue; auto m = c.audio->findMinMax (0, (int) s, n); float mid = y + rowH * 0.5f, h = rowH * 0.42f;
          g.drawVerticalLine (x, mid - jmin (1.0f, m.getEnd()) * h, mid - jmax (-1.0f, m.getStart()) * h + 1); } }
    }
    int px = toX (pos); g.setColour (Colours::red); if (px >= head) g.drawVerticalLine (px, (float) rulerY, (float) bottom);
  }
};
