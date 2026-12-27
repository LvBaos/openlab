#pragma once
#include <JuceHeader.h>
using namespace juce;
struct StartScreen : Component, ListBoxModel {
  RecentlyOpenedFilesList recent; ListBox list { "projects", this };
  TextButton bNew { "+ New project" }, bOpen { "Open..." }, bBack { "Back to studio" };
  std::function<void()> onNew, onBrowse, onBack; std::function<void (File)> onOpen;
  StartScreen() {
    for (auto* c : std::initializer_list<Component*> { &list, &bNew, &bOpen, &bBack }) addAndMakeVisible (c);
    list.setRowHeight (56); list.setColour (ListBox::backgroundColourId, Colour (0xff17181d));
    bNew.onClick = [this] { onNew(); }; bOpen.onClick = [this] { onBrowse(); }; bBack.onClick = [this] { onBack(); };
  }
  void refresh() { recent.setMaxNumberOfItems (20); recent.removeNonExistentFiles(); list.updateContent(); repaint(); }
  int getNumRows() override { return recent.getNumFiles(); }
  void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override {
    if (row >= recent.getNumFiles()) return; const File f = recent.getFile (row);
    if (selected) g.fillAll (Colour (0xff262b36));
    g.setColour (Colours::white); g.setFont (18.0f); g.drawText (f.getFileNameWithoutExtension(), 16, 6, w - 32, 24, Justification::left);
    g.setColour (Colours::grey); g.setFont (13.0f); g.drawText (f.getLastModificationTime().formatted ("%d/%m/%Y %H:%M") + "  -  " + f.getParentDirectory().getFullPathName(), 16, h - 24, w - 32, 18, Justification::left);
  }
  void listBoxItemClicked (int row, const MouseEvent&) override { if (row < recent.getNumFiles()) onOpen (recent.getFile (row)); }
  void paint (Graphics& g) override {
    g.fillAll (Colour (0xff0b0c0f)); g.setColour (Colours::white); g.setFont (30.0f); g.drawText ("OpenLab  |  Projects", list.getX(), 24, 400, 40, Justification::left);
    if (getNumRows() == 0) { g.setColour (Colours::grey); g.setFont (16.0f); g.drawText ("No recent projects yet", list.getBounds().withHeight (60).translated (0, -64), Justification::centredRight); }
  }
  void resized() override {
    auto a = getLocalBounds().withSizeKeepingCentre (jmin (760, getWidth() - 40), getHeight()).withTrimmedTop (80).withTrimmedBottom (24);
    auto row = a.removeFromTop (44); bNew.setBounds (row.removeFromLeft (180)); bOpen.setBounds (row.removeFromLeft (130).reduced (8, 0)); bBack.setBounds (row.removeFromRight (150));
    list.setBounds (a.withTrimmedTop (16));
  }
};
