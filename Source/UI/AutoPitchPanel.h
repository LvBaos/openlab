#pragma once
#include "../Audio/Engine.h"
#include "Theme.h"
using namespace juce;
struct AutoPitchPanel : Component {
  Engine& e; ToggleButton power { "AutoPitch ON" }; Slider amount; ComboBox key, scale; TextButton modes[5];
  AutoPitchPanel (Engine& en) : e (en) {
    for (auto* c : std::initializer_list<Component*> { &power, &amount, &key, &scale }) addAndMakeVisible (c);
    makeKnob (amount); key.addItemList ({ "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }, 1); scale.addItemList ({ "Chromatic","Major","Minor" }, 1);
    power.onClick = [this] { e.cur().params.on[Pitch] = power.getToggleState(); };
    amount.onValueChange = [this] { e.cur().params.amt[Pitch] = (float) amount.getValue(); repaint(); };
    key.onChange = [this] { e.cur().params.key = key.getSelectedId() - 1; };
    scale.onChange = [this] { e.cur().params.scale = scale.getSelectedId() - 1; };
    const char* n[] = { "Classic", "Natural", "Robot", "Duet", "Big Harmony" };
    for (int i = 0; i < 5; ++i) { addAndMakeVisible (modes[i]); modes[i].setButtonText (n[i]); modes[i].onClick = [this, i] { mode (i); }; }
  }
  void mode (int i) {
    auto& p = e.cur().params; const float amt[] = { 0.6f, 0.2f, 1.0f, 0.6f, 0.6f };
    p.on[Pitch] = true; p.amt[Pitch] = amt[i]; p.on[Harmony] = i >= 3; p.amt[Harmony] = i == 4 ? 0.8f : 0.5f; p.on[Wide] = i == 4; p.amt[Wide] = 0.8f; refresh();
  }
  void refresh() {
    auto& p = e.cur().params; power.setToggleState (p.on[Pitch], dontSendNotification); amount.setValue (p.amt[Pitch], dontSendNotification);
    key.setSelectedId (p.key + 1, dontSendNotification); scale.setSelectedId (p.scale + 1, dontSendNotification); repaint();
  }
  void paint (Graphics& g) override { g.setColour (Colours::white); g.drawText (String (roundToInt (amount.getValue() * 100)) + " %", amount.getX(), amount.getBottom(), amount.getWidth(), 20, Justification::centred); }
  void resized() override {
    auto a = getLocalBounds().withSizeKeepingCentre (jmin (640, getWidth()), getHeight()).reduced (8);
    auto left = a.removeFromLeft (230); power.setBounds (left.removeFromTop (30));
    for (int i = 0; i < 5; ++i) modes[i].setBounds (left.getX() + (i % 2) * 112, left.getY() + 8 + (i / 2) * 44, 108, 38);
    auto right = a.removeFromRight (160); scale.setBounds (right.removeFromTop (70).removeFromBottom (30)); key.setBounds (right.removeFromTop (44).removeFromBottom (30));
    amount.setBounds (a.withTrimmedBottom (22));
  }
};
