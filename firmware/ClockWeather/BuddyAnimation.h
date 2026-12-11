#pragma once

#include <math.h>
#include <stdint.h>

// Independent of Wi-Fi and the display driver; all timing tolerates millis wrap.
struct BuddyAnimation {
  float gazeX = 0;
  float gazeY = 0;
  float targetX = 0;
  float targetY = 0;
  float openness = 1;
  uint32_t randomState = 1;
  uint32_t previous = 0;
  uint32_t nextGaze = 0;
  uint32_t nextBlink = 0;
  uint32_t blinkStart = 0;
  bool blinking = false;
  bool doubleBlink = false;

  uint32_t pick(uint32_t minimum, uint32_t maximum) {
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return minimum + randomState % (maximum - minimum);
  }

  void begin(uint32_t now, uint32_t seed) {
    randomState = seed ? seed : 1;
    previous = now;
    nextGaze = now + 800;
    nextBlink = now + 1800;
  }

  void update(uint32_t now) {
    uint32_t elapsed = now - previous;
    previous = now;
    if (static_cast<int32_t>(now - nextGaze) >= 0) {
      targetX = static_cast<int>(pick(0, 23)) - 11;
      targetY = static_cast<int>(pick(0, 13)) - 6;
      nextGaze = now + pick(900, 2800);
    }
    float blend = 1.0f - expf(-static_cast<float>(elapsed) / 140.0f);
    gazeX += (targetX - gazeX) * blend;
    gazeY += (targetY - gazeY) * blend;
    if (!blinking && static_cast<int32_t>(now - nextBlink) >= 0) {
      blinking = true;
      blinkStart = now;
    }
    if (blinking) {
      uint32_t age = now - blinkStart;
      if (age >= 320) {
        blinking = false;
        openness = 1;
        bool repeat = !doubleBlink && pick(0, 5) == 0;
        nextBlink = now + (repeat ? 130 : pick(2400, 5800));
        doubleBlink = repeat;
      } else if (age < 120) {
        openness = 1.0f - age / 120.0f;
      } else if (age < 180) {
        openness = 0;
      } else {
        openness = (age - 180) / 140.0f;
      }
    }
  }
};
