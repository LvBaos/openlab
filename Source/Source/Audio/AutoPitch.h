#pragma once
#include <JuceHeader.h>
using namespace juce;

// YIN-style detector + two-head delay-line shifter
struct AutoPitch {
  static constexpr int N = 2048, R = 8192;
  float hist[N] {}, ring[R] {}; int h = 0, w = 0; double sr = 48000; float phase = 0, ratio = 1, target = 1, heard = 0, goal = 0; int custom = -1;
  void detect (int key, int scale) {
    float x[N]; for (int i = 0; i < N; ++i) x[i] = hist[(h + i) % N];
    int lo = int (sr / 900), hi = jmin (int (sr / 70), N / 2), best = 0; float sum = 0, prev = 1; bool dip = false;
    for (int t = 1; t < hi; ++t) {
      float d = 0; for (int i = 0; i < N / 2; ++i) { float e = x[i] - x[i + t]; d += e * e; }
      sum += d; float c = sum > 0 ? d * t / sum : 1;
      if (t > lo) { if (dip && c > prev) { best = t - 1; break; } if (c < 0.15f) dip = true; }
      prev = c;
    }
    target = 1; heard = goal = 0; if (best == 0) return;
    float note = 69 + 12 * std::log2 (float (sr / best) / 440.0f), bestNote = note, dist = 99;
    static const int masks[] = { 0xfff, 0xab5, 0x5ad }; // chromatic, major, minor
    for (int n = int (note) - 2; n <= int (note) + 3; ++n)
      if (custom >= 0 ? (custom >> ((n % 12 + 12) % 12)) & 1 : (masks[scale] >> (((n - key) % 12 + 12) % 12)) & 1)
        if (std::abs (n - note) < dist) { dist = std::abs (n - note); bestNote = float (n); }
    target = std::pow (2.0f, (bestNote - note) / 12.0f); heard = note; goal = bestNote;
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

