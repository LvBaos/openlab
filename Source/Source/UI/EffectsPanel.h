#pragma once
#include "../Audio/Engine.h"
#include "Theme.h"
using namespace juce;
// shows only the effects that are switched on, one card each
struct EffectsPanel : Component {
  Engine& e; std::function<void (int)> preset; Viewport view; Component strip; TextButton add { "+ Add Effect" };
  struct Card : Component {
    Slider knob; TextButton close { "x" }; String name;
    void paint (Graphics& g) override { g.setColour (Colour (0xff1c1e25)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 10); g.setColour (Colours::white); g.drawText (name, 8, 8, getWidth() - 36, 20, Justification::left); }
    void resized() override { close.setBounds (getWidth() - 28, 6, 22, 22); knob.setBounds (getLocalBounds().withTrimmedTop (36).reduced (16, 8)); }
  };
  OwnedArray<Card> cards;
  EffectsPanel (Engine& en) : e (en) { view.setViewedComponent (&strip, false); view.setScrollBarsShown (false, true); addAndMakeVisible (view); strip.addAndMakeVisible (add); add.onClick = [this] { menu(); }; }
  void menu() {
    static const std::pair<const char*, std::vector<Fx>> groups[] = { { "Polish", { Gate, DeEss, Comp, Limit } }, { "EQ", { Low, Mid, High } },
      { "Drive", { Drive, Fuzz, Crush, Amp } }, { "Modulation", { Chorus, Flanger, Phaser, Trem, Gater, Wah } }, { "Pitch", { Shift, Harmony } },
      { "Space", { Delay, Echo, Verb, Shimmer, Wide } }, { "Utility", { Vol, Reverse } } };
    PopupMenu m, pre;
    for (auto& [title, list] : groups) { PopupMenu sub; for (auto f : list) sub.addItem (1 + f, names[f], ! e.cur().params.on[f].load()); m.addSubMenu (title, sub); }
    const char* p[] = { "Brighter", "Echo", "Punchy", "Room", "Leveller", "Dirty", "Toasty", "Vocal chain", "Guitar rig" };
    for (int i = 0; i < 9; ++i) pre.addItem (100 + i, p[i]);
    m.addSeparator(); m.addSubMenu ("Presets", pre);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (add), [this] (int id) {
      if (id >= 100) preset (id - 99); else if (id > 0) { e.cur().params.on[id - 1] = true; refresh(); } });
  }
  void refresh() {
    cards.clear(); auto& p = e.cur().params;
    for (int f = 1; f < NumFx; ++f) if (p.on[f]) {
      auto* c = cards.add (new Card()); c->name = names[f]; makeKnob (c->knob); c->knob.setValue (p.amt[f], dontSendNotification);
      c->knob.onValueChange = [this, c, f] { e.cur().params.amt[f] = (float) c->knob.getValue(); };
      c->close.onClick = [this, f, safe = SafePointer<EffectsPanel> (this)] { e.cur().params.on[f] = false; MessageManager::callAsync ([safe] { if (safe != nullptr) safe->refresh(); }); };
      c->addAndMakeVisible (c->knob); c->addAndMakeVisible (c->close); strip.addAndMakeVisible (c);
    }
    resized();
  }
  void resized() override {
    view.setBounds (getLocalBounds().reduced (8)); int h = view.getHeight() - 12, x = 0;
    for (auto* c : cards) { c->setBounds (x, 0, 140, h); x += 148; }
    add.setBounds (x, 0, 140, h); strip.setSize (x + 140, h);
  }
};
