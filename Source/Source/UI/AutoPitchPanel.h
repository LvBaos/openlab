#pragma once
#include "../Audio/Engine.h"
#include "Theme.h"
using namespace juce;
struct AutoPitchPanel : Component, Timer {
  Engine& e; ToggleButton power { "AutoPitch" }; Slider amount; ComboBox key, scale; TextButton modes[5], notes[12];
  float heard = 0, goal = 0;
  AutoPitchPanel (Engine& en) : e (en) {
    for (auto* c : std::initializer_list<Component*> { &power, &amount, &key, &scale }) addAndMakeVisible (c);
    makeKnob (amount); key.addItemList (noteNames(), 1); scale.addItemList ({ "Chromatic","Major","Minor" }, 1);
    power.onClick = [this] { e.cur().params.on[Pitch] = power.getToggleState(); };
    amount.onValueChange = [this] { e.cur().params.amt[Pitch] = (float) amount.getValue(); repaint(); };
    key.onChange = [this] { e.cur().params.key = key.getSelectedId() - 1; e.cur().params.custom = -1; refresh(); };
    scale.onChange = [this] { e.cur().params.scale = scale.getSelectedId() - 1; e.cur().params.custom = -1; refresh(); };
    const char* n[] = { "Classic", "Natural", "Robot", "Duet", "Big Harmony" };
    for (int i = 0; i < 5; ++i) { addAndMakeVisible (modes[i]); modes[i].setButtonText (n[i]); modes[i].onClick = [this, i] { mode (i); }; }
    for (int i = 0; i < 12; ++i) { addAndMakeVisible (notes[i]); notes[i].setButtonText (noteNames()[i]);
      notes[i].onClick = [this, i] { e.cur().params.custom = mask() ^ (1 << i); refresh(); }; }
    startTimerHz (20);
  }
  static StringArray noteNames() { return { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }; }
  int mask() {
    auto& p = e.cur().params; if (p.custom >= 0) return p.custom;
    const int base[] = { 0xfff, 0xab5, 0x5ad }; const int m = base[p.scale.load()], k = p.key;
    return ((m << k) | (m >> (12 - k))) & 0xfff;
  }
  void mode (int i) {
    auto& p = e.cur().params; const float amt[] = { 0.6f, 0.2f, 1.0f, 0.6f, 0.6f };
    p.on[Pitch] = true; p.amt[Pitch] = amt[i]; p.on[Harmony] = i >= 3; p.amt[Harmony] = i == 4 ? 0.8f : 0.5f; p.on[Wide] = i == 4; p.amt[Wide] = 0.8f; refresh();
  }
  void refresh() {
    auto& p = e.cur().params; power.setToggleState (p.on[Pitch], dontSendNotification); amount.setValue (p.amt[Pitch], dontSendNotification);
    key.setSelectedId (p.key + 1, dontSendNotification); scale.setSelectedId (p.scale + 1, dontSendNotification); repaint();
  }
  void timerCallback() override {
    if (! isVisible() || e.tracks.empty()) return; heard = e.cur().params.heard; goal = e.cur().params.goal;
    const int m = mask();
    for (int i = 0; i < 12; ++i) { const bool target = heard > 0 && (int) goal % 12 == i, on = (m >> i) & 1;
      const bool black = String (noteNames()[i]).containsChar ('#');
      notes[i].setColour (TextButton::buttonColourId, target ? Colour (0xff19c3a6) : ! on ? Colour (0xff15161a) : black ? Colour (0xff3a3f4d) : Colour (0xffd8dbe2));
      notes[i].setColour (TextButton::textColourOffId, ! on ? Colours::grey : (black || target) ? Colours::white : Colours::black); }
    repaint();
  }
  void paint (Graphics& g) override {
    const int x = getWidth() / 2 - 150, w = 300, y = getHeight() - 92;
    g.setColour (Colours::white); g.setFont (15.0f);
    const float a = (float) amount.getValue();
    g.drawText (String (a < 0.35f ? "Light" : a < 0.75f ? "Medium" : "Heavy") + "  " + String (roundToInt (a * 100)) + "%", amount.getX(), amount.getBottom(), amount.getWidth(), 18, Justification::centred);
    const String text = heard > 0 ? noteNames()[roundToInt (heard) % 12] + " -> " + noteNames()[(int) goal % 12] : String ("Sing to see your note (Monitor on)");
    g.drawText (text, x, y, w, 18, Justification::centred);
    g.setColour (Colour (0xff353842)); g.fillRoundedRectangle ((float) x, y + 22.0f, (float) w, 6.0f, 3.0f); g.fillRect (x + w / 2, y + 18, 2, 14);
    if (heard > 0) { const float off = jlimit (-1.0f, 1.0f, heard - goal); g.setColour (std::abs (off) < 0.15f ? Colour (0xff19c3a6) : Colours::orange);
      g.fillEllipse (x + w * 0.5f + off * w * 0.5f - 6, y + 19.0f, 12, 12); }
  }
  void resized() override {
    auto a = getLocalBounds().withSizeKeepingCentre (jmin (680, getWidth()), getHeight()).reduced (6);
    auto keys = a.removeFromBottom (48); const int kw = keys.getWidth() / 12;
    for (auto& n : notes) n.setBounds (keys.removeFromLeft (kw).reduced (2));
    a.removeFromBottom (44);
    auto left = a.removeFromLeft (230); power.setBounds (left.removeFromTop (26));
    for (int i = 0; i < 5; ++i) modes[i].setBounds (left.getX() + (i % 2) * 112, left.getY() + 2 + (i / 2) * 30, 108, 27);
    auto right = a.removeFromRight (160); key.setBounds (right.removeFromTop (40).reduced (0, 5)); scale.setBounds (right.removeFromTop (40).reduced (0, 5));
    amount.setBounds (a.withTrimmedBottom (18));
  }
};
