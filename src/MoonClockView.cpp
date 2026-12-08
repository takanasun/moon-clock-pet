#include "MoonClockJaFont.h"
#include "MoonClockView.h"

#include <math.h>
#include <time.h>

static float computeSkyPhase(const tm& local);

#include "MoonClockCharacter.h"
#include "MoonClockMoonTexture.h"
#include "MoonClockRobot.h"
#include "MoonClockPets.h"
#include "MoonClockHero.h"
#include "MoonClockPets2.h"
#include "MoonClockPets3.h"
#include "MoonClockSleep.h"
#include "MoonClockSky.h"
#include "config.h"

namespace {

constexpr unsigned long kFrameIntervalMs = 66;   // ~15 fps; SPI push dominates
constexpr unsigned long kFlushSweepMs = 2200;  // water crosses the screen right -> left
constexpr unsigned long kFlushHoldMs = 350;    // screen full of water
constexpr unsigned long kFlushDrainMs = 700;   // water drains, scene resets
constexpr unsigned long kHopMs = 900;            // one hop cycle
constexpr float kHopHeightPx = 40.0f;

constexpr double kSynodicDays = 29.530588853;
constexpr int64_t kNewMoonEpochUnix = 947182440;  // 2000-01-06 18:14 UTC



// The artwork was laid out on a 386x386 square; the real panel can be larger,
// so absolute positions are mapped (uniform scale, centred) onto the display.
float layoutScale() {
  const int32_t side = min(M5.Display.width(), M5.Display.height());
  return static_cast<float>(side) / 386.0f;
}
int32_t layoutX(float x) {
  const float s = layoutScale();
  return static_cast<int32_t>(lroundf((static_cast<float>(M5.Display.width()) - 386.0f * s) * 0.5f + x * s));
}
int32_t layoutY(float y) {
  const float s = layoutScale();
  return static_cast<int32_t>(lroundf((static_cast<float>(M5.Display.height()) - 386.0f * s) * 0.5f + y * s));
}

constexpr int kSeasonSpring = 0;
constexpr int kSeasonSummer = 1;
constexpr int kSeasonAutumn = 2;
constexpr int kSeasonWinter = 3;


// Background stars, generated once with a fixed seed. Fewer are drawn when
// the moon is fuller, so the same stars appear in the same order.
constexpr int kMaxStars = 160;
struct Star {
  int16_t x;
  int16_t y;
  uint8_t size;
};
Star gStars[kMaxStars];
bool gStarsReady = false;

void initStars() {
  uint32_t seed = 0x2F6E2B1u;
  auto next = [&seed]() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed >> 4;
  };
  for (int i = 0; i < kMaxStars; ++i) {
    int32_t x = 0;
    int32_t y = 0;
    do {
      x = static_cast<int32_t>(next() % 386);
      y = static_cast<int32_t>(next() % 386);
    } while ((x - 193) * (x - 193) + (y - 193) * (y - 193) > 185 * 185);
    gStars[i] = {static_cast<int16_t>(x), static_cast<int16_t>(y),
                 static_cast<uint8_t>(next() % 8 == 0 ? 2 : 1)};
  }
  gStarsReady = true;
}

// Twinkle factor 0.35..1.0 for a star index at time now.
float twinkle(unsigned long now, int i) {
  const float t = static_cast<float>(now) * (0.004f + 0.0007f * static_cast<float>(i % 7)) +
                  static_cast<float>(i) * 1.7f;
  return 0.675f + 0.325f * sinf(t);
}

uint16_t scaledColor(M5Canvas& canvas, int r, int g, int b, float k) {
  return canvas.color565(static_cast<uint8_t>(r * k), static_cast<uint8_t>(g * k),
                         static_cast<uint8_t>(b * k));
}

void drawConstellationSet(M5Canvas& canvas, const SkyConstellation& c, int base,
                          unsigned long now) {
  const uint16_t lineColor = canvas.color565(95, 130, 185);
  for (size_t i = 0; i < c.lineCount; ++i) {
    const SkyLine& l = c.lines[i];
    canvas.drawLine(layoutX(c.stars[l.a].x), layoutY(c.stars[l.a].y),
                    layoutX(c.stars[l.b].x), layoutY(c.stars[l.b].y), lineColor);
  }
  for (size_t i = 0; i < c.starCount; ++i) {
    const SkyStar& s = c.stars[i];
    const int32_t px = layoutX(s.x);
    const int32_t py = layoutY(s.y);
    const float k = twinkle(now, base + static_cast<int>(i));
    if (s.brightness >= 2) {
      canvas.fillCircle(px, py, 2, scaledColor(canvas, 255, 245, 225, k));
      canvas.drawPixel(px + 3, py, scaledColor(canvas, 200, 210, 255, k));
      canvas.drawPixel(px - 3, py, scaledColor(canvas, 200, 210, 255, k));
      canvas.drawPixel(px, py + 3, scaledColor(canvas, 200, 210, 255, k));
      canvas.drawPixel(px, py - 3, scaledColor(canvas, 200, 210, 255, k));
    } else if (s.brightness == 1) {
      canvas.fillCircle(px, py, 1, scaledColor(canvas, 240, 242, 255, k));
    } else {
      canvas.drawPixel(px, py, scaledColor(canvas, 220, 225, 255, k));
    }
  }
}

// ---- 24 solar terms (dates of 2026; they move by at most a day) --------------
enum : uint16_t {
  kOutStraw = 1, kOutUmbrella = 2, kOutSunglasses = 4, kOutFlower = 8, kOutCrown = 16,
  kOutLeaf = 32, kOutScarf = 64, kOutBeanie = 128, kOutSnowCap = 256, kOutYuzu = 512,
  kOutLadybug = 1024, kOutSweat = 2048, kOutRedLeaf = 4096,
};
enum : uint8_t { kExHydrangea = 1, kExDragonfly = 2, kExFirefly = 4, kExGlare = 8 };
enum : uint8_t { kFxNone = 0, kFxSnow = 1, kFxRain = 2, kFxPetals = 3, kFxLeaves = 4 };

struct TermInfo {
  uint16_t key;      // month*100 + day when the term starts
  const char* name;  // UTF-8 (drawn with the Japanese font)
  uint16_t outfit;
  uint8_t pilePercent;  // snow cover as % of screen height
  uint8_t effect;
  uint8_t extras;
};
// Calendar order starting at Shokan (Jan 5).
constexpr TermInfo kTerms[24] = {
    {105, "小寒", kOutScarf | kOutBeanie | kOutSnowCap, 16, kFxSnow, 0},
    {120, "大寒", kOutScarf | kOutBeanie | kOutSnowCap, 20, kFxSnow, 0},
    {204, "立春", kOutScarf | kOutFlower, 9, kFxNone, 0},
    {219, "雨水", kOutScarf | kOutUmbrella, 3, kFxRain, 0},
    {305, "啓蟄", kOutLadybug, 0, kFxNone, 0},
    {320, "春分", kOutFlower, 0, kFxPetals, 0},
    {405, "清明", kOutCrown, 0, kFxPetals, 0},
    {420, "穀雨", kOutUmbrella, 0, kFxRain, 0},
    {505, "立夏", kOutStraw, 0, kFxNone, 0},
    {521, "小満", kOutLeaf, 0, kFxNone, 0},
    {606, "芒種", kOutUmbrella, 0, kFxRain, kExHydrangea | kExFirefly},
    {621, "夏至", kOutStraw | kOutSunglasses, 0, kFxNone, kExFirefly},
    {707, "小暑", kOutStraw | kOutSunglasses, 0, kFxNone, 0},
    {723, "大暑", kOutSunglasses | kOutSweat, 0, kFxNone, kExGlare},
    {807, "立秋", kOutStraw, 0, kFxNone, kExDragonfly | kExGlare},
    {823, "処暑", 0, 0, kFxNone, kExDragonfly},
    {907, "白露", 0, 0, kFxNone, kExDragonfly},
    {923, "秋分", kOutRedLeaf, 0, kFxLeaves, 0},
    {1008, "寒露", kOutRedLeaf | kOutScarf, 0, kFxLeaves, 0},
    {1023, "霜降", kOutRedLeaf | kOutScarf, 0, kFxLeaves, 0},
    {1107, "立冬", kOutScarf | kOutBeanie, 0, kFxNone, 0},
    {1122, "小雪", kOutScarf | kOutBeanie, 2, kFxSnow, 0},
    {1207, "大雪", kOutScarf | kOutBeanie, 7, kFxSnow, 0},
    {1222, "冬至", kOutScarf | kOutBeanie | kOutYuzu, 12, kFxSnow, 0},
};

int termIndexForKey(int key) {
  int found = 23;  // Jan 1-4 still belongs to Toji
  for (int i = 0; i < 24; ++i) {
    if (kTerms[i].key <= key) {
      found = i;
    }
  }
  return found;
}

int seasonOfTerm(int term) {
  if (term >= 2 && term <= 7) return kSeasonSpring;
  if (term >= 8 && term <= 13) return kSeasonSummer;
  if (term >= 14 && term <= 19) return kSeasonAutumn;
  return kSeasonWinter;
}

constexpr int kTreePlum = 4;

int seasonOfMonth(int month) {
  if (month >= 3 && month <= 5) return kSeasonSpring;
  if (month >= 6 && month <= 8) return kSeasonSummer;
  if (month >= 9 && month <= 11) return kSeasonAutumn;
  return kSeasonWinter;
}

// Layout relative to the display size (designed for the 386x386 round panel).
int32_t moonCenterX() { return M5.Display.width() / 2; }
int32_t moonCenterY() { return M5.Display.height() / 2 - 36; }
int32_t moonRadius() {
  const int32_t side = min(M5.Display.width(), M5.Display.height());
  return side * 26 / 100;
}
int32_t hopGroundY() { return moonCenterY() + moonRadius() * 62 / 100; }
int32_t hopMinX() { return moonCenterX() - 62; }
int32_t hopMaxX() { return moonCenterX() + 8; }

// Falling particles: snow (winter night), cherry petals (spring morning and
// day), red leaves (autumn afternoon), rain (summer evening).
enum class Effect : uint8_t { None, Snow, Petals, Leaves, Rain };

constexpr int kParticleCount = 60;
struct Particle {
  float x;
  float y;
  float speed;
  float sway;
  float phase;
  float drift;
};
Particle gParticles[kParticleCount];
Effect gParticleEffect = Effect::None;
uint32_t gRngSeed = 0x9E3779B9u;

uint32_t nextRandom() {
  gRngSeed ^= gRngSeed << 13;
  gRngSeed ^= gRngSeed >> 17;
  gRngSeed ^= gRngSeed << 5;
  return gRngSeed >> 4;
}

float randomRange(float lo, float hi) {
  return lo + (hi - lo) * static_cast<float>(nextRandom() % 1000) / 1000.0f;
}

void spawnParticle(Particle& p, Effect e, bool fromTop, int slot = -1) {
  const float width = static_cast<float>(M5.Display.width());
  if (slot >= 0) {
    // Initial fill: one particle per vertical strip so they cover the full width.
    const float strip = width / static_cast<float>(kParticleCount);
    p.x = (static_cast<float>(slot) + randomRange(0.0f, 1.0f)) * strip;
  } else {
    p.x = randomRange(0.0f, width);
  }
  p.y = fromTop ? randomRange(-60.0f, 0.0f) : randomRange(0.0f, static_cast<float>(M5.Display.height()));
  p.phase = randomRange(0.0f, 6.28f);
  p.drift = 0.0f;
  switch (e) {
    case Effect::Snow:
      p.speed = randomRange(1.0f, 2.2f);
      p.sway = randomRange(0.3f, 0.8f);
      break;
    case Effect::Petals:
    case Effect::Leaves:
      p.speed = e == Effect::Petals ? randomRange(1.0f, 2.0f) : randomRange(1.4f, 2.4f);
      p.sway = e == Effect::Petals ? randomRange(0.8f, 1.8f) : randomRange(0.8f, 1.6f);
      p.drift = randomRange(-1.4f, -0.3f);  // blown to the left by the wind
      if (e == Effect::Petals && nextRandom() % 2 == 0) {
        // Shed from the tree crown at the right edge.
        p.x = static_cast<float>(layoutX(randomRange(300.0f, 385.0f)));
        p.y = static_cast<float>(layoutY(randomRange(215.0f, 300.0f)));
        p.drift = randomRange(-2.4f, -0.8f);
      }
      break;
    case Effect::Rain:
      p.speed = randomRange(9.0f, 13.0f);
      p.sway = 0.0f;
      break;
    default:
      p.speed = 0.0f;
      p.sway = 0.0f;
      break;
  }
}

void drawWeatherEffect(M5Canvas& canvas, Effect e) {
  if (e == Effect::None) {
    gParticleEffect = Effect::None;
    return;
  }
  if (e != gParticleEffect) {
    for (int i = 0; i < kParticleCount; ++i) {
      // Shuffle strips so neighbouring particles do not fall in lock-step.
      spawnParticle(gParticles[i], e, false, (i * 17) % kParticleCount);
    }
    gParticleEffect = e;
  }

  const uint16_t snowColor = canvas.color565(245, 248, 255);
  const uint16_t petalColor = canvas.color565(255, 183, 197);
  const uint16_t petalLight = canvas.color565(255, 215, 225);
  const uint16_t leafYellow = canvas.color565(250, 210, 50);
  const uint16_t leafColorA = canvas.color565(205, 45, 30);
  const uint16_t leafColorB = canvas.color565(235, 140, 45);
  const uint16_t rainColor = canvas.color565(150, 180, 220);

  for (int i = 0; i < kParticleCount; ++i) {
    Particle& p = gParticles[i];
    p.y += p.speed;
    p.phase += 0.12f;
    p.x += sinf(p.phase) * p.sway + p.drift;
    if (p.y > static_cast<float>(M5.Display.height()) || p.x < -10.0f ||
        p.x > static_cast<float>(M5.Display.width()) + 10.0f) {
      spawnParticle(p, e, true);
    }
    const int32_t x = static_cast<int32_t>(p.x);
    const int32_t y = static_cast<int32_t>(p.y);
    switch (e) {
      case Effect::Snow:
        canvas.fillCircle(x, y, i % 3 == 0 ? 2 : 1, snowColor);
        break;
      case Effect::Petals: {
        // Tumbling petal: width oscillates as it turns over.
        const int32_t rx = 1 + static_cast<int32_t>(3.0f * fabsf(sinf(p.phase * 0.7f)));
        const int32_t ry = (i % 3 == 0) ? 3 : 2;
        canvas.fillEllipse(x, y, rx, ry, (i % 4 == 0) ? petalLight : petalColor);
        break;
      }
      case Effect::Leaves: {
        // Leaf = rotating diamond (two triangles) in red / yellow / orange.
        const float ang = p.phase * 0.5f + static_cast<float>(i);
        const float ca = cosf(ang);
        const float sa = sinf(ang);
        const float len = (i % 3 == 0) ? 7.0f : 5.5f;
        const float wid = len * 0.45f;
        const int32_t x1 = x + static_cast<int32_t>(ca * len);
        const int32_t y1 = y + static_cast<int32_t>(sa * len);
        const int32_t x2 = x - static_cast<int32_t>(ca * len);
        const int32_t y2 = y - static_cast<int32_t>(sa * len);
        const int32_t x3 = x + static_cast<int32_t>(-sa * wid);
        const int32_t y3 = y + static_cast<int32_t>(ca * wid);
        const int32_t x4 = x - static_cast<int32_t>(-sa * wid);
        const int32_t y4 = y - static_cast<int32_t>(ca * wid);
        const uint16_t col = (i % 3 == 0) ? leafColorA : ((i % 3 == 1) ? leafYellow : leafColorB);
        canvas.fillTriangle(x1, y1, x3, y3, x4, y4, col);
        canvas.fillTriangle(x2, y2, x3, y3, x4, y4, col);
        break;
      }
      case Effect::Rain:
        canvas.drawLine(x, y, x - 3, y + 10, rainColor);
        break;
      default:
        break;
    }
  }
}

}  // namespace

void MoonClockView::setActive(bool active, unsigned long now) {
  if (active && !canvasReady_) {
    canvas_.setPsram(true);
    canvas_.setColorDepth(16);
    canvasReady_ = canvas_.createSprite(M5.Display.width(), M5.Display.height()) != nullptr;
    if (!canvasReady_) {
      Serial.println("[moon] failed to allocate canvas");
      return;
    }
  }
  if (active == active_) {
    return;
  }
  active_ = active;
  if (active_) {
    lastFrameMs_ = 0;
    hopStartMs_ = now;
    hopMovingLeft_ = false;
    hopFromX_ = hopMinX();
    hopToX_ = hopMaxX();
    Serial.println("[moon] clock view on");
  } else {
    Serial.println("[moon] clock view off");
  }
}

void MoonClockView::update(unsigned long now, uint32_t unixUtc, bool timeValid,
                           int batteryLevel, bool charging) {
  if (!active_ || !canvasReady_) {
    return;
  }
  if (lastFrameMs_ != 0 && now - lastFrameMs_ < kFrameIntervalMs) {
    return;
  }
  lastFrameMs_ = now;
  lastUnix_ = unixUtc;
  lastUnixValid_ = timeValid;
  if (editing_) {
    if (now - editActivityMs_ > 90000UL) {
      editing_ = false;  // idle timeout: discard
    } else {
      drawTimeEdit(now);
      canvas_.pushSprite(&M5.Display, 0, 0);
      return;
    }
  }
  batteryLevel_ = batteryLevel;
  batteryCharging_ = charging;

  if (now - hopStartMs_ >= kHopMs) {
    hopStartMs_ = now;
    hopFromX_ = hopToX_;
    const int32_t minX = moonCenterX() - 80;
    const int32_t maxX = moonCenterX() + 16;
    // Chase the nearest falling or landed sweet, otherwise hop back and forth.
    int32_t target = (hopFromX_ > (hopMinX() + hopMaxX()) / 2) ? hopMinX() : hopMaxX();
    float bestDist = 1e9f;
    for (const Sweet& sw : sweets_) {
      if (!sw.active || now < sw.spawnMs) {
        continue;
      }
      const float dist = fabsf(sw.x - 32.0f - static_cast<float>(hopFromX_));
      if (dist < bestDist) {
        bestDist = dist;
        int32_t t = static_cast<int32_t>(sw.x) - 32;
        target = t < minX ? minX : (t > maxX ? maxX : t);
      }
    }
    hopToX_ = target;
    hopMovingLeft_ = hopToX_ < hopFromX_ ? true : (hopToX_ > hopFromX_ ? false : hopMovingLeft_);
  }

  if (flushMs_ != 0 && !flushReset_ && now - flushMs_ >= kFlushSweepMs + kFlushHoldMs) {
    // Clawd was washed off the left edge: start over from the middle.
    flushReset_ = true;
    hopStartMs_ = now;
    hopFromX_ = hopToX_ = (hopMinX() + hopMaxX()) / 2;
    cheerStartMs_ = now;
    cheerUntilMs_ = now + 1500;
  }

  drawFrame(now, unixUtc, timeValid);
  if (alarmRinging_) {
    drawAlarmOverlay(now);
  }
  canvas_.pushSprite(&M5.Display, 0, 0);
}

void MoonClockView::drawFrame(unsigned long now, uint32_t unixUtc, bool timeValid) {
  const int32_t cx = moonCenterX();
  const int32_t cy = moonCenterY();
  const int32_t r = moonRadius();

  // Moon phase from the mean synodic month (accurate to well under a day).
  double ageSeconds = fmod(static_cast<double>(unixUtc) -
                               static_cast<double>(kNewMoonEpochUnix),
                           kSynodicDays * 86400.0);
  if (ageSeconds < 0.0) {
    ageSeconds += kSynodicDays * 86400.0;
  }
  const float ageDays = static_cast<float>(ageSeconds / 86400.0);
  const float phase = 2.0f * 3.14159265f * ageDays / static_cast<float>(kSynodicDays);
  const float illum = (1.0f - cosf(phase)) / 2.0f;  // 0 new .. 1 full

  // Local calendar time (JST offset from config).
  tm local = {};
  char timeText[8] = "--:--";
  char secText[4] = "--";
  char dateText[28] = "----/--/--";
  if (timeValid) {
    const time_t localRaw = static_cast<time_t>(
        static_cast<int64_t>(unixUtc) + static_cast<int64_t>(CLOCK_DISPLAY_UTC_OFFSET_MINUTES) * 60LL);
    gmtime_r(&localRaw, &local);
    snprintf(timeText, sizeof(timeText), "%02d:%02d", local.tm_hour, local.tm_min);
    snprintf(secText, sizeof(secText), "%02d", local.tm_sec);
    static const char* const kWeekEn[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    snprintf(dateText, sizeof(dateText), "%04d/%02d/%02d (%s)",
             local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, kWeekEn[local.tm_wday % 7]);
  }
  sleeping_ = (timeValid && local.tm_hour >= 1 && local.tm_hour < 6) || sleepPreview_;
  if (page_ == Page::Pomodoro) {
    drawPomodoroPage(now);
    return;
  }
  if (page_ == Page::Alarm) {
    drawAlarmPage(now);
    return;
  }
  if (page_ == Page::Games) {
    drawGamesPage(now);
    return;
  }
  if (page_ == Page::Steps) {
    drawStepsPage(now);
    return;
  }
  if (page_ == Page::Dex) {
    drawDexPage(now);
    return;
  }
  if (page_ == Page::Settings) {
    drawSettingsPage(now);
    return;
  }
  skyPhase_ = timeValid ? computeSkyPhase(local) : 3.0f;
  const bool night = skyPhase_ >= 2.0f;
  const int dateKey = timeValid ? (local.tm_mon + 1) * 100 + local.tm_mday : 0;
  const int termIdx = timeValid ? termIndexForKey(dateKey) : -1;
  const TermInfo* term = termIdx >= 0 ? &kTerms[termIdx] : nullptr;
  int season = termIdx >= 0 ? seasonOfTerm(termIdx) : -1;
  // Rainy season (tsuyu): June 1 - Jul 18.
  const bool rainy = timeValid && dateKey >= 601 && dateKey <= 718;
  outfit_ = term ? term->outfit : 0;
  extras_ = term ? term->extras : 0;
  uint8_t fx = term ? term->effect : kFxNone;
  int pile = term ? term->pilePercent : 0;
  if (rainy) {
    outfit_ = static_cast<uint16_t>((outfit_ & ~(kOutStraw | kOutSunglasses | kOutSweat)) | kOutUmbrella);
    extras_ |= kExHydrangea;
    fx = kFxRain;
  }
  skyGrey_ = rainy;
  // Autumn lasts through November; fallen leaves pile up, reaching about 1/7 of
  // the screen height in November.
  int leafPile = 0;
  if (timeValid && dateKey >= 1008 && dateKey <= 1130) {
    leafPile = dateKey >= 1101 ? 14 : (dateKey >= 1023 ? 7 : 3);
  }
  if (timeValid && dateKey >= 1101 && dateKey <= 1130) {
    season = kSeasonAutumn;
    fx = kFxLeaves;
    pile = 0;
  }

  drawSky(night, season, illum, now);
  // The moon sits in the sky: trees, snow, water and falling effects pass in front.
  // The dark side only looks right against a dark sky: until the sky is nearly
  // black the moon blends into the sky colour (dark side as a faint ghost).
  drawMoon(cx, cy, r, ageDays, skyPhase_ >= 2.6f);
  if (sunny_ && season >= 0 && season != kSeasonAutumn) {
    int style = season;
    if (termIdx >= 2 && termIdx <= 4) style = kTreePlum;
    if (termIdx == 7) style = kSeasonSummer;  // young green leaves
    drawTree(style);
  }
  drawSnowPile(pile, now);
  drawLeafPile(leafPile);

  // Falling effect from the solar term; summer evenings add rain.
  Effect effect = Effect::None;
  switch (fx) {
    case kFxSnow: effect = Effect::Snow; break;
    case kFxRain: effect = Effect::Rain; break;
    case kFxPetals: effect = Effect::Petals; break;
    case kFxLeaves: effect = Effect::Leaves; break;
    default: break;
  }
  if (timeValid && effect == Effect::None) {
    // Every season has its own falling effect, day and night.
    switch (season) {
      case kSeasonSpring: effect = Effect::Petals; break;
      case kSeasonSummer: effect = Effect::Rain; break;
      case kSeasonAutumn: effect = Effect::Leaves; break;
      case kSeasonWinter: effect = Effect::Snow; break;
      default: break;
    }
  }
  if (season == kSeasonSummer) {
    // In the rainy season the water is only about 1/7 of the screen height so
    // the hydrangeas stay visible.
    waterLevelFrac_ = rainy ? 0.714f : 0.28f;
    updateWater(now);
    drawWater();
  } else {
    waterInit_ = false;
  }
  drawExtras(night, now);
  drawWeatherEffect(canvas_, effect);

  const uint16_t textColor = night ? canvas_.color565(235, 240, 238)
                                   : canvas_.color565(28, 38, 66);
  canvas_.setTextDatum(middle_center);
  // Thin halo around the text when snow is piled up behind it. The halo is
  // dark for light text (night) and white for dark text (day).
  const uint16_t halo = night ? canvas_.color565(20, 28, 55) : canvas_.color565(250, 252, 255);
  const bool needOutline = pile > 0 || leafPile > 0 || season == kSeasonSummer;
  static const int8_t kOff[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
  auto drawText = [&](const char* text, int32_t x, int32_t y, uint16_t color) {
    if (needOutline) {
      canvas_.setTextColor(halo);
      for (const auto& o : kOff) {
        canvas_.drawString(text, x + o[0], y + o[1]);
      }
    }
    canvas_.setTextColor(color);
    canvas_.drawString(text, x, y);
  };
  canvas_.setFont(&fonts::Font7);
  {
    // HH:MM at full size with the seconds at half size beside it, sharing the baseline.
    const int32_t timeY = cy + r + 40;
    const int32_t timeW = canvas_.textWidth(timeText);
    canvas_.setTextSize(0.5f);
    const int32_t secW = canvas_.textWidth(secText);
    canvas_.setTextSize(1.0f);
    const int32_t gap = 6;
    const int32_t timeX = cx - (gap + secW) / 2;
    drawText(timeText, timeX, timeY, textColor);
    canvas_.setTextDatum(bottom_left);
    canvas_.setTextSize(0.5f);
    const int32_t secX = timeX + timeW / 2 + gap;
    const int32_t secY = timeY + 24;
    if (needOutline) {
      canvas_.setTextColor(halo);
      for (const auto& o : kOff) {
        canvas_.drawString(secText, secX + o[0], secY + o[1]);
      }
    }
    canvas_.setTextColor(textColor);
    canvas_.drawString(secText, secX, secY);
    canvas_.setTextSize(1.0f);
    canvas_.setTextDatum(middle_center);
  }
  const uint16_t subColor = night ? canvas_.color565(150, 156, 170) : canvas_.color565(60, 75, 105);
  canvas_.setFont(&fonts::Font2);
  drawText(dateText, cx, cy + r + 84, subColor);
  // Today's steps on the bottom line, with a footprint mark instead of a unit.
  if (stepsValid_) {
    char steps[16];
    snprintf(steps, sizeof(steps), "%u", static_cast<unsigned>(todaySteps_));
    canvas_.setFont(&fonts::Font2);
    const int32_t numW = canvas_.textWidth(steps);
    const int32_t iconW = 20;
    const int32_t gap = 5;
    const int32_t left = cx - (iconW + gap + numW) / 2;
    const int32_t fy = cy + r + 106;
    // two footprints: sole (ellipse) + toes (dots)
    auto foot = [&](int32_t fx, int32_t sy) {
      const uint16_t col = subColor;
      canvas_.fillEllipse(fx, sy - 3, 3, 4, col);
      canvas_.fillCircle(fx - 2, sy + 3, 1, col);
      canvas_.fillCircle(fx, sy + 4, 1, col);
      canvas_.fillCircle(fx + 2, sy + 3, 1, col);
    };
    foot(left + 5, fy + 2);
    foot(left + 14, fy - 2);
    canvas_.setTextDatum(middle_left);
    if (needOutline) {
      canvas_.setTextColor(halo);
      for (const auto& o : kOff) {
        canvas_.drawString(steps, left + iconW + gap + o[0], fy + o[1]);
      }
    }
    canvas_.setTextColor(subColor);
    canvas_.drawString(steps, left + iconW + gap, fy);
  }
  canvas_.setTextDatum(top_left);

  drawBattery();

  updateSweets(now);
  drawSweets(now);

  // Character hopping on the moon's surface.
  const float p = now >= hopStartMs_
                      ? static_cast<float>(now - hopStartMs_) / static_cast<float>(kHopMs)
                      : 0.0f;
  const float progress = p > 1.0f ? 1.0f : p;
  const float x = hopFromX_ + (hopToX_ - hopFromX_) * progress;
  if (eventShown() != 0) {
    drawEventDeco(now, eventShown(), moonCenterX() + moonRadius() * 78 / 100, hopGroundY());
  }
  drawCharacter(now, static_cast<int32_t>(lroundf(x)), hopGroundY(), progress, hopMovingLeft_);
  if (outingPhase_ == 2) {
    canvas_.setTextDatum(middle_center);
    canvas_.setFont(&kJaFont16);
    canvas_.setTextColor(canvas_.color565(210, 215, 235));
    canvas_.drawString("おでかけちゅう…", moonCenterX(), hopGroundY() - 24);
    canvas_.setTextDatum(top_left);
  }
  drawCare(now);
}

// ---- Care ---------------------------------------------------------------------
namespace {
enum CareKind { kCareFood = 0, kCareMedicine = 1, kCareToilet = 2 };
constexpr int32_t kCareButtonR = 27;
constexpr int32_t kCareHitR = 46;
constexpr unsigned long kCareSickAfterMs = 3600000UL;   // poop left for 1 h
constexpr unsigned long kCareHungrySickMs = 7200000UL;  // unfed for 2 h
}  // namespace

static int32_t careRowY() {
  const int32_t timeY = moonCenterY() + moonRadius() + 40;
  return timeY - 27 - kCareButtonR - 6;
}

void MoonClockView::careButtonPos(int kind, int32_t& x, int32_t& y) const {
  switch (kind) {
    // Keep the buttons above the HH:MM band (its top is ~27 px above timeY).
    case kCareFood: x = layoutX(106); y = careRowY(); break;
    case kCareMedicine: x = layoutX(285); y = careRowY() - 2 * kCareButtonR - 6; break;
    default: x = layoutX(285); y = careRowY(); break;
  }
}

bool MoonClockView::careButtonAt(int32_t px, int32_t py) const {
  if (!active_ || page_ != Page::Clock || editing_) {
    return false;
  }
  const bool vis[3] = {hungry_, sick_, poopCount_ > 0};
  for (int k = 0; k < 3; ++k) {
    if (!vis[k]) continue;
    int32_t bx, by;
    careButtonPos(k, bx, by);
    const int32_t dx = px - bx;
    const int32_t dy = py - by;
    if (dx * dx + dy * dy <= kCareHitR * kCareHitR) {
      return true;
    }
  }
  return false;
}

bool MoonClockView::clockTap(int32_t px, int32_t py, unsigned long now) {
  if (!careButtonAt(px, py)) {
    return false;
  }
  // The nearest visible button within reach wins.
  int best = -1;
  int32_t bestD = kCareHitR * kCareHitR + 1;
  for (int k = 0; k < 3; ++k) {
    const bool vis = k == kCareFood ? hungry_ : (k == kCareMedicine ? sick_ : poopCount_ > 0);
    if (!vis) continue;
    int32_t bx, by;
    careButtonPos(k, bx, by);
    const int32_t dx = px - bx;
    const int32_t dy = py - by;
    if (dx * dx + dy * dy < bestD) {
      bestD = dx * dx + dy * dy;
      best = k;
    }
  }
  for (int k = best; k >= 0; k = -1) {
    if (k == kCareFood) {
      hungry_ = false;
      foodAnimMs_ = now;
      eatMs_ = now + 600;
      cheerStartMs_ = now + 600;
      cheerUntilMs_ = now + 2000;
      mood_ = mood_ + 20.0f > 100.0f ? 100.0f : mood_ + 20.0f;
      if (poopDueMs_ == 0 || poopDueMs_ - now > 1500000UL) {
        poopDueMs_ = now + static_cast<unsigned long>(randomRange(10.0f, 25.0f) * 60000.0f);
      }
      Serial.println("[care] fed");
    } else if (k == kCareMedicine) {
      sick_ = false;
      sickGraceMs_ = now;
      medMs_ = now;
      cheerStartMs_ = now;
      cheerUntilMs_ = now + 1500;
      mood_ = mood_ + 15.0f > 100.0f ? 100.0f : mood_ + 15.0f;
      Serial.println("[care] medicine");
    } else {
      flushPoop_ = poopCount_;
      poopCount_ = 0;
      poopMs_ = 0;
      flushMs_ = now;
      flushReset_ = false;
      dizzyUntilMs_ = now + kFlushSweepMs;
      mood_ = mood_ + 8.0f > 100.0f ? 100.0f : mood_ + 8.0f;
      Serial.println("[care] flushed");
    }
    careDirty_ = true;
    return true;
  }
  return false;
}

bool MoonClockView::petTouch(int32_t x, int32_t y, bool wasPressed, bool isPressed, unsigned long now) {
  if (!active_ || page_ != Page::Clock || editing_) {
    petting_ = false;
    return false;
  }
  if (outingPhase_ != 0) {
    petting_ = false;
    return false;
  }
  if (wasPressed && hatchMs_ == 0 && ((egg_ && eggReady_) || eggPreview_)) {
    hatchMs_ = now;  // touch the egg: it hatches in a puff of smoke
    petting_ = false;
    Serial.println("[care] hatch");
    return true;
  }
  if (egg_ || eggPreview_) {
    petting_ = false;
    return false;
  }
  if (petBudgetMs_ == 0) petBudgetMs_ = now;
  petBudget_ += static_cast<float>(now - petBudgetMs_) / 20000.0f;  // +1 per 20 s
  petBudgetMs_ = now;
  if (petBudget_ > 10.0f) petBudget_ = 10.0f;
  if (wasPressed) {
    const int32_t left = charX_ + 32 - charW_ / 2 - 14;
    const int32_t right = left + charW_ + 28;
    const int32_t top = charTop_ - 14;
    const int32_t bottom = charTop_ + charH_ + 14;
    petting_ = x >= left && x <= right && y >= top && y <= bottom;
    petLastX_ = x;
    petLastY_ = y;
    petPath_ = 0.0f;
  }
  if (!petting_) {
    return false;
  }
  if (!isPressed) {
    petting_ = false;  // finger lifted
    return true;
  }
  const float dx = static_cast<float>(x - petLastX_);
  const float dy = static_cast<float>(y - petLastY_);
  const float d = sqrtf(dx * dx + dy * dy);
  petLastX_ = x;
  petLastY_ = y;
  if (d < 80.0f) petPath_ += d;
  while (petPath_ >= 50.0f) {
    petPath_ -= 50.0f;
    if (petBudget_ >= 1.0f) {
      petBudget_ -= 1.0f;
      mood_ = mood_ + 1.0f > 100.0f ? 100.0f : mood_ + 1.0f;
    }
    // Happy while being stroked.
    if (now >= cheerUntilMs_) {
      cheerStartMs_ = now;
    }
    cheerUntilMs_ = now + 900;
  }
  return true;
}

void MoonClockView::careTestStep(unsigned long now) {
  // 0: hungry  1: poop  2: sick  3: clear everything
  switch (careTestStep_ % 4) {
    case 0:
      hungry_ = true;
      hungryMs_ = now;
      break;
    case 1:
      if (poopCount_ == 0) poopMs_ = now;
      if (poopCount_ < 3) ++poopCount_;
      break;
    case 2:
      sick_ = true;
      break;
    default:
      hungry_ = false;
      sick_ = false;
      poopCount_ = 0;
      poopDueMs_ = 0;
      mood_ = 50.0f;
      break;
  }
  careTestStep_ = (careTestStep_ + 1) % 4;
  careDirty_ = true;
  careAlert_ = true;
  Serial.printf("[care] test step -> %d\n", careTestStep_);
}

void MoonClockView::careTick(unsigned long now, uint32_t unixUtc, bool timeValid) {
  if (!careInit_) {
    careInit_ = true;
    lastCareMs_ = now;
    return;
  }
  const float dtMin = static_cast<float>(now - lastCareMs_) / 60000.0f;
  lastCareMs_ = now;
  if (dtMin <= 0.0f || dtMin > 5.0f) {
    return;
  }
  // Mood: neglect pulls it down, otherwise it drifts back toward "normal".
  float rate = 0.0f;
  if (hungry_ && now - hungryMs_ > 600000UL) rate -= 0.2f;
  rate -= 0.2f * static_cast<float>(poopCount_);
  if (sick_) rate -= 0.33f;
  // Sweets: none for a whole day makes Clawd grumpy; too many (350 kcal or more
  // in a day) slowly spoils the mood as well.
  if (timeValid && lastSweetUnix_ != 0 && unixUtc > lastSweetUnix_ &&
      unixUtc - lastSweetUnix_ > 86400UL) {
    rate -= 0.2f;
  }
  if (sweetKcalToday_ >= 350.0f) rate -= 0.15f;
  if (rate == 0.0f) {
    rate = mood_ > 50.0f ? -0.1f : 0.1f;
    if (fabsf(mood_ - 50.0f) < 0.1f * dtMin) rate = 0.0f;
  }
  mood_ += rate * dtMin;
  if (timeValid) {
    moodSum_ += mood_ * dtMin;
    moodMin_ += dtMin;
  }
  mood_ = mood_ < 0.0f ? 0.0f : (mood_ > 100.0f ? 100.0f : mood_);
  if (now - lastCareSaveMs_ >= 300000UL) {  // mood drifts: save every 5 min
    lastCareSaveMs_ = now;
    careDirty_ = true;
  }

  if (!(dexSeen_ & (1UL << petIdx_))) {
    dexSeen_ |= (1UL << petIdx_);
    careDirty_ = true;
  }
  // Outing progress (also when the time is not valid).
  if (outingPhase_ == 1 && now - outingMs_ >= 1600) {
    outingPhase_ = 2;
    outingMs_ = now;
  } else if (outingPhase_ == 2 && now - outingMs_ >= outingAwayMs_) {
    outingPhase_ = 3;
    outingMs_ = now;
    // Bring back a souvenir, a new one if possible.
    int item = static_cast<int>(random(12));
    for (int k = 0; k < 12; ++k) {
      const int cand = (item + k) % 12;
      if (!(souvenirMask_ & (1u << cand))) {
        item = cand;
        break;
      }
    }
    souvenirGot_ = static_cast<int8_t>(item);
    souvenirMsgUntilMs_ = now + 13000;
    if (!outingTest_) {
      souvenirMask_ |= static_cast<uint16_t>(1u << item);
      mood_ = mood_ + 3.0f > 100.0f ? 100.0f : mood_ + 3.0f;
      careDirty_ = true;
    }
    cheerStartMs_ = now;
    cheerUntilMs_ = now + 4600;
  } else if (outingPhase_ == 3 && now - outingMs_ >= 1600) {
    outingPhase_ = 0;
    outingTest_ = false;
  }
  bool daytime = true;
  if (timeValid) {
    tm local = {};
    const time_t localRaw = static_cast<time_t>(
        static_cast<int64_t>(unixUtc) + static_cast<int64_t>(CLOCK_DISPLAY_UTC_OFFSET_MINUTES) * 60LL);
    gmtime_r(&localRaw, &local);
    daytime = local.tm_hour >= 7 && local.tm_hour < 22;
    // The 3-day period ends at 22:00: the pet turns into an egg when it goes to bed.
    const int32_t period = static_cast<int32_t>((localRaw + 7200) / 86400) / 3;
    eggReady_ = local.tm_hour >= 6 && local.tm_hour < 22;
    if (petPeriod_ < 0) {
      petPeriod_ = period;  // first run: keep the current pet
      careDirty_ = true;
    } else if (period != petPeriod_) {
      const float avg = moodMin_ > 1.0f ? moodSum_ / moodMin_ : 50.0f;
      // 0 Clawd, 1 bunny, 2 blue bear, 3 sheep, 4 cream bear, 5 bat, 6 mushroom, 7 skull cat
      uint8_t evolved = 0;
      if (avg <= 15.0f) {
        evolved = 9;                                    // purple jacket
      } else if (avg < 30.0f) {
        static const uint8_t kBad[3] = {5, 6, 7};       // bat, mushroom, skull cat
        evolved = kBad[period % 3];
        for (int k = 0; k < 3; ++k) {
          const uint8_t cand = kBad[(period + k) % 3];
          if (!(dexSeen_ & (1UL << cand))) {
            evolved = cand;
            break;
          }
        }
      } else if (period & 1) {
        // Odd periods: a guest. Guests you have not met come first.
        static const uint8_t kGuests[26] = {1,  2,  3,  4,  10, 11, 12, 13, 14, 15, 16, 17, 18,
                                            19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
        const int base = (period / 2) % 26;
        evolved = kGuests[base];
        for (int k = 0; k < 26; ++k) {
          const uint8_t cand = kGuests[(base + k) % 26];
          if (!(dexSeen_ & (1UL << cand))) {
            evolved = cand;
            break;
          }
        }
      } else {
        evolved = avg >= 70.0f ? 8 : 0;                 // red jacket (good care only) / Clawd
      }
      Serial.printf("[care] egg avgMood=%.1f -> next pet %d\n", avg, evolved);
      nextPet_ = evolved;
      egg_ = true;
      petPeriod_ = period;
      moodSum_ = 0.0f;
      moodMin_ = 0.0f;
      careDirty_ = true;
    }
    const int32_t dayKey = local.tm_year * 400 + local.tm_yday;
    // Daily step goal reached: cheer, a mood bonus, once a day.
    if (stepsValid_ && todaySteps_ >= goalSteps_ && goalDoneKey_ != dayKey) {
      goalDoneKey_ = dayKey;
      mood_ = mood_ + 10.0f > 100.0f ? 100.0f : mood_ + 10.0f;
      cheerStartMs_ = now;
      cheerUntilMs_ = now + 4000;
      goalMsgUntilMs_ = now + 8000;
      if (daytime) careAlert_ = true;
      careDirty_ = true;
      Serial.printf("[care] step goal %u reached\n", static_cast<unsigned>(goalSteps_));
    }
    // Mood history for the phone page: one sample every 30 minutes.
    if (moodHistSampleMs_ == 0 || now - moodHistSampleMs_ >= 1800000UL) {
      moodHistSampleMs_ = now;
      moodHist_[moodHistHead_] = static_cast<uint8_t>(mood_ + 0.5f);
      moodHistHead_ = (moodHistHead_ + 1) % kMoodHistSize;
      if (moodHistCount_ < kMoodHistSize) ++moodHistCount_;
      moodHistLastUnix_ = unixUtc;
      careDirty_ = true;
    }
    // Seasonal event of the day: a greeting and a little mood bonus, once per event day.
    {
      int ev = 0;
      const int mon = local.tm_mon + 1;
      const int md = local.tm_mday;
      if (mon == 1 && md <= 3) ev = 1;
      else if (mon == 2 && md == 3) ev = 2;
      else if (mon == 2 && md == 14) ev = 3;
      else if (mon == 3 && md == 3) ev = 4;
      else if (mon == 5 && md == 5) ev = 5;
      else if (mon == 7 && md == 7) ev = 6;
      else if (mon == 10 && md == 31) ev = 8;
      else if (mon == 12 && (md == 24 || md == 25)) ev = 9;
      else if (mon == 12 && md == 31) ev = 10;
      else if ((mon == 9 && md >= 8) || (mon == 10 && md <= 10)) {
        // Moon viewing: the day the moon is closest to full.
        double age = fmod(static_cast<double>(unixUtc) + 43200.0 - static_cast<double>(kNewMoonEpochUnix),
                          kSynodicDays * 86400.0);
        if (age < 0.0) age += kSynodicDays * 86400.0;
        const double d = age / 86400.0;
        if (d > 14.0 && d < 15.6) ev = 7;
      }
      eventToday_ = static_cast<int8_t>(ev);
      if (ev != 0 && eventDoneKey_ != dayKey && daytime) {
        eventDoneKey_ = dayKey;
        eventMsgUntilMs_ = now + 12000;
        mood_ = mood_ + 3.0f > 100.0f ? 100.0f : mood_ + 3.0f;
        cheerStartMs_ = now;
        cheerUntilMs_ = now + 3000;
        careDirty_ = true;
        Serial.printf("[care] event %d\n", ev);
      }
    }
    // Walking far makes the pet go out and bring back a souvenir.
    if (outingDayKey_ != dayKey) {
      outingDayKey_ = dayKey;
      outingMask_ = 0;
      careDirty_ = true;
    }
    if (stepsValid_ && outingPhase_ == 0 && daytime && !hungry_ && !sick_ && poopCount_ == 0 && !sleeping_) {
      static const uint16_t kOutingSteps[3] = {1500, 4000, 8000};
      for (int m = 0; m < 3; ++m) {
        if (todaySteps_ >= kOutingSteps[m] && !(outingMask_ & (1u << m))) {
          outingMask_ |= static_cast<uint8_t>(1u << m);
          outingPhase_ = 1;
          outingMs_ = now;
          outingAwayMs_ = 70000UL + static_cast<unsigned long>(random(50000));
          outingTest_ = false;
          careDirty_ = true;
          Serial.println("[care] outing");
          break;
        }
      }
    }
    if (dayKey != sweetDayKey_) {
      sweetDayKey_ = dayKey;
      sweetKcalToday_ = 0.0f;
    }
    if (lastSweetUnix_ == 0) {
      lastSweetUnix_ = unixUtc;  // start the "a day without sweets" clock
      careDirty_ = true;
    }
    static const int kMealHours[3] = {7, 12, 18};
    for (int s = 0; s < 3; ++s) {
      if (local.tm_hour == kMealHours[s] && local.tm_min < 30) {
        const int32_t key = (local.tm_year * 400 + local.tm_yday) * 4 + s;
        if (key != lastMealKey_) {
          lastMealKey_ = key;
          if (!hungry_) {
            hungry_ = true;
            hungryMs_ = now;
          }
          careAlert_ = true;
          careDirty_ = true;
          Serial.printf("[care] hungry (meal %d:00)\n", kMealHours[s]);
        }
      }
    }
  }
  // At night (22:00-7:00) nothing goes wrong: no new poop, no hunger, no new sickness,
  // and the timers that lead to sickness stand still.
  static unsigned long lastCareNow = 0;
  unsigned long careDt = now - lastCareNow;
  lastCareNow = now;
  if (careDt > 5000UL) careDt = 0;
  const bool night = timeValid && !daytime;
  if (night) {
    if (hungry_) {
      hungry_ = false;
      careDirty_ = true;
    }
    if (poopCount_ > 0) poopMs_ += careDt;
    if (poopDueMs_ != 0 && static_cast<long>(now - poopDueMs_) >= 0) {
      poopDueMs_ = now + static_cast<unsigned long>(randomRange(30.0f, 90.0f) * 60000.0f);
    }
  }
  if (poopDueMs_ != 0 && static_cast<long>(now - poopDueMs_) >= 0) {
    poopDueMs_ = 0;
    if (poopCount_ < 3) {
      if (poopCount_ == 0) poopMs_ = now;
      ++poopCount_;
      if (daytime) careAlert_ = true;
      careDirty_ = true;
      Serial.printf("[care] poop x%d\n", poopCount_);
    }
  }
  // Poop keeps coming on its own (every 40-90 min) until three have piled up.
  if (poopDueMs_ == 0 && poopCount_ < 3) {
    poopDueMs_ = now + static_cast<unsigned long>(randomRange(40.0f, 90.0f) * 60000.0f);
  }
  const bool graceOver = sickGraceMs_ == 0 || now - sickGraceMs_ > 1800000UL;
  if (!sick_ && graceOver && !night &&
      ((poopCount_ > 0 && now - poopMs_ > kCareSickAfterMs) ||
       (hungry_ && now - hungryMs_ > kCareHungrySickMs))) {
    sick_ = true;
    careDirty_ = true;
    if (daytime) careAlert_ = true;
    Serial.println("[care] sick");
  }
}

void MoonClockView::careMoodTint(uint16_t pixel, uint16_t& out) const {
  out = pixel;
  if (shownPet() != 0) {
    // Other pets keep their own colours: the mood only washes them with a tint.
    float k;
    int tr, tg, tb;
    if (mood_ < 20.0f) { k = 0.55f; tr = 38; tg = 34; tb = 44; }
    else if (mood_ < 40.0f) { k = 0.35f; tr = 150; tg = 92; tb = 205; }
    else if (mood_ < 60.0f) { return; }
    else if (mood_ < 80.0f) { k = 0.30f; tr = 250; tg = 205; tb = 70; }
    else { k = 0.30f; tr = 255; tg = 140; tb = 190; }
    const int pr = ((pixel >> 11) & 0x1F) * 255 / 31;
    const int pg = ((pixel >> 5) & 0x3F) * 255 / 63;
    const int pb = (pixel & 0x1F) * 255 / 31;
    if (0.3f * pr + 0.59f * pg + 0.11f * pb < 70.0f) {
      return;  // keep eyes and dark details
    }
    out = canvas_.color565(static_cast<int>(pr + (tr - pr) * k), static_cast<int>(pg + (tg - pg) * k),
                           static_cast<int>(pb + (tb - pb) * k));
    return;
  }
  const bool black = mood_ < 20.0f;
  if (pixel == 0x18A2) {
    if (black) out = 0xFFFF;  // grumpy: white eyes in a black body
    return;
  }
  int tr, tg, tb;
  if (mood_ < 20.0f) {
    tr = 38; tg = 34; tb = 44;       // black
  } else if (mood_ < 40.0f) {
    tr = 150; tg = 92; tb = 205;     // purple
  } else if (mood_ < 60.0f) {
    return;                          // orange: the normal colour
  } else if (mood_ < 80.0f) {
    tr = 250; tg = 205; tb = 70;     // yellow
  } else {
    tr = 255; tg = 140; tb = 190;    // pink
  }
  // Keep the artwork's shading: scale the new colour by the pixel's brightness
  // relative to the normal body colour.
  const int r = ((pixel >> 11) & 0x1F) * 255 / 31;
  const int g = ((pixel >> 5) & 0x3F) * 255 / 63;
  const int b = (pixel & 0x1F) * 255 / 31;
  const float luma = 0.3f * r + 0.59f * g + 0.11f * b;
  const float base = 0.3f * 216.0f + 0.59f * 100.0f + 0.11f * 72.0f;
  float f = luma / base;
  f = f > 1.25f ? 1.25f : f;
  auto cl = [](float v) { return static_cast<int>(v > 255.0f ? 255.0f : v); };
  out = canvas_.color565(cl(tr * f), cl(tg * f), cl(tb * f));
}

void MoonClockView::drawCareIcon(int kind, int32_t x, int32_t y) {
  M5Canvas& c = canvas_;
  switch (kind) {
    case kCareFood: {  // rice ball
      c.fillTriangle(x, y - 11, x - 11, y + 8, x + 11, y + 8, c.color565(250, 250, 245));
      c.fillCircle(x - 6, y + 6, 5, c.color565(250, 250, 245));
      c.fillCircle(x + 6, y + 6, 5, c.color565(250, 250, 245));
      c.fillRect(x - 5, y + 2, 10, 8, c.color565(30, 70, 50));
      break;
    }
    case kCareMedicine: {  // capsule
      c.fillRoundRect(x - 12, y - 6, 24, 12, 6, c.color565(250, 250, 250));
      c.fillCircle(x - 6, y, 6, c.color565(235, 70, 80));
      c.fillRect(x - 6, y - 6, 7, 12, c.color565(235, 70, 80));
      c.drawLine(x - 8, y - 3, x - 3, y - 3, c.color565(255, 190, 190));
      break;
    }
    default: {  // toilet
      c.fillRoundRect(x - 8, y - 12, 16, 8, 2, c.color565(240, 245, 250));
      c.fillRoundRect(x - 11, y - 4, 22, 10, 4, c.color565(240, 245, 250));
      c.fillRect(x - 6, y + 5, 12, 6, c.color565(190, 198, 210));
      c.fillRect(x - 8, y - 2, 16, 3, c.color565(120, 190, 255));
      break;
    }
  }
}

void MoonClockView::drawCareButton(int kind, int32_t x, int32_t y, unsigned long now) {
  const float pulse = 0.5f + 0.5f * sinf(static_cast<float>(now) * 0.008f);
  uint16_t ring = canvas_.color565(255, static_cast<int>(180 + 60 * pulse), 90);
  if (kind == kCareMedicine) ring = canvas_.color565(255, static_cast<int>(110 + 70 * pulse), 130);
  if (kind == kCareToilet) ring = canvas_.color565(110, static_cast<int>(190 + 50 * pulse), 255);
  canvas_.fillCircle(x, y, kCareButtonR, canvas_.color565(22, 28, 52));
  canvas_.drawCircle(x, y, kCareButtonR, ring);
  canvas_.drawCircle(x, y, kCareButtonR - 1, ring);
  drawCareIcon(kind, x, y);
}

static const char* const kSouvenirNames[12] = {"みかん", "どんぐり", "ひまわり", "かいがら", "ほしのかけら", "よつばのクローバー",
                                               "きれいないし", "とりのはね", "きっぷ", "おはな", "すず", "ふうりん"};
static const char* const kEventGreetings[11] = {"", "あけましておめでとう！", "まめまきだ〜！", "ハッピーバレンタイン！",
                                                "ひなまつりだよ〜", "こいのぼりだ〜！", "たなばただよ！",
                                                "おつきみだ〜！", "トリックオアトリート！", "メリークリスマス！", "よいおとしを〜！"};

void MoonClockView::drawCare(unsigned long now) {
  M5Canvas& c = canvas_;
  const int32_t groundY = hopGroundY();
  // Poop on the ground to the right of the moon.
  const bool flushing = flushMs_ != 0 && now - flushMs_ < kFlushSweepMs;
  const int32_t flushFx = flushing ? flushFrontX(now) : (1 << 20);
  const int poopN = flushing ? flushPoop_ : poopCount_;
  for (int i = 0; i < poopN; ++i) {
    int32_t px = layoutX(266.0f + 20.0f * i);
    if (px > flushFx - 14) px = flushFx - 14;
    const int32_t py = groundY + 2;
    const uint16_t brown = c.color565(140, 85, 40);
    const uint16_t light = c.color565(175, 115, 60);
    c.fillEllipse(px, py, 11, 5, brown);
    c.fillEllipse(px, py - 6, 8, 5, brown);
    c.fillEllipse(px, py - 11, 5, 4, brown);
    c.fillTriangle(px - 2, py - 14, px + 2, py - 14, px, py - 19, brown);
    c.drawLine(px - 6, py - 7, px - 3, py - 9, light);
    c.fillRect(px - 3, py - 8, 2, 2, c.color565(30, 20, 20));
    c.fillRect(px + 2, py - 8, 2, 2, c.color565(30, 20, 20));
    // stink lines
    const float t = static_cast<float>(now) * 0.004f + i;
    for (int s = -1; s <= 1; s += 2) {
      const int32_t sx = px + s * 9 + static_cast<int32_t>(sinf(t + s) * 2.0f);
      c.drawLine(sx, py - 14, sx + 2, py - 20, c.color565(150, 190, 90));
    }
  }
  // Rice ball dropping onto Clawd.
  if (foodAnimMs_ != 0 && now - foodAnimMs_ < 600) {
    const float t = static_cast<float>(now - foodAnimMs_) / 600.0f;
    const int32_t fy = static_cast<int32_t>(charTop_ - 60 + (70 * t));
    drawCareIcon(kCareFood, charX_ + 32, fy);
  }
  // Medicine sparkles around Clawd.
  if (medMs_ != 0 && now - medMs_ < 1000) {
    const float t = static_cast<float>(now - medMs_) / 1000.0f;
    for (int i = 0; i < 6; ++i) {
      const float a = static_cast<float>(i) * 1.047f + t * 3.0f;
      const int32_t sx = charX_ + 32 + static_cast<int32_t>(cosf(a) * (20.0f + 26.0f * t));
      const int32_t sy = charTop_ + charH_ / 2 + static_cast<int32_t>(sinf(a) * (16.0f + 22.0f * t));
      c.fillCircle(sx, sy, 2, c.color565(255, 240, 150));
      c.drawLine(sx - 4, sy, sx + 4, sy, c.color565(255, 250, 200));
      c.drawLine(sx, sy - 4, sx, sy + 4, c.color565(255, 250, 200));
    }
  }
  // Speech bubble: sick > hungry > poop.
  const char* msg = nullptr;
  static char souvenirMsgBuf[40];
  if (flushing) {
    msg = "あらら〜";
  } else if (outingPhase_ == 1) {
    msg = "いってきます！";
  } else if (outingPhase_ == 3) {
    msg = "ただいま〜！";
  } else if (now < souvenirMsgUntilMs_ && souvenirGot_ >= 0 && outingPhase_ == 0) {
    snprintf(souvenirMsgBuf, sizeof(souvenirMsgBuf), "おみやげは%s！", kSouvenirNames[souvenirGot_]);
    msg = souvenirMsgBuf;
  } else if (now < eventMsgUntilMs_ && eventShown() != 0 && !sick_) {
    msg = kEventGreetings[eventShown() % 11];
  } else if (now < goalMsgUntilMs_ && !sick_) {
    msg = "もくひょうたっせい！";
  } else if (sick_) {
    msg = "ぐったり…";
  } else if (hungry_) {
    msg = "おなかすいた";
  } else if (poopCount_ > 0) {
    msg = "うんち！";
  }
  if (msg != nullptr) {
    c.setFont(&kJaFont16);
    c.setTextDatum(middle_center);
    const int32_t w = c.textWidth(msg) + 16;
    const int32_t h = 24;
    const int32_t mid = charX_ + 32;
    int32_t bx = mid - w / 2;
    if (bx < 6) bx = 6;
    if (bx + w > c.width() - 6) bx = c.width() - 6 - w;
    const int32_t bob = static_cast<int32_t>(sinf(static_cast<float>(now) * 0.006f) * 2.0f);
    int32_t by = charTop_ - h - 10 + bob;
    if (by < layoutY(44)) by = layoutY(44);
    c.fillRoundRect(bx, by, w, h, 9, c.color565(255, 255, 255));
    c.drawRoundRect(bx, by, w, h, 9, c.color565(70, 80, 110));
    c.fillTriangle(mid - 5, by + h - 1, mid + 5, by + h - 1, mid, by + h + 7, c.color565(255, 255, 255));
    c.setTextColor(c.color565(40, 45, 70));
    c.drawString(msg, bx + w / 2, by + h / 2);
    c.setTextDatum(top_left);
    if (now < souvenirMsgUntilMs_ && souvenirGot_ >= 0 && outingPhase_ == 0 && msg == souvenirMsgBuf) {
      drawSouvenirIcon(souvenirGot_, bx + w + 16, by + h / 2, 11);
    }
  }
  // Action buttons.
  const bool vis[3] = {hungry_, sick_, poopCount_ > 0};
  for (int k = 0; k < 3; ++k) {
    if (!vis[k]) continue;
    int32_t bx, by;
    careButtonPos(k, bx, by);
    drawCareButton(k, bx, by, now);
  }
  drawFlushWater(now);
}

int32_t MoonClockView::flushFrontX(unsigned long now) const {
  const int32_t w = M5.Display.width();
  if (flushMs_ == 0 || now - flushMs_ >= kFlushSweepMs) {
    return -80;
  }
  const float t = static_cast<float>(now - flushMs_) / static_cast<float>(kFlushSweepMs);
  return static_cast<int32_t>(static_cast<float>(w + 50) - static_cast<float>(w + 130) * t);
}

// Water rushing from the right edge to the left edge, filling the screen; then
// it drains away downwards while the scene starts over.
void MoonClockView::drawFlushWater(unsigned long now) {
  if (flushMs_ == 0) {
    return;
  }
  const unsigned long el = now - flushMs_;
  const unsigned long total = kFlushSweepMs + kFlushHoldMs + kFlushDrainMs;
  if (el >= total) {
    flushMs_ = 0;
    return;
  }
  M5Canvas& c = canvas_;
  const int32_t w = c.width();
  const int32_t h = c.height();
  const uint16_t blue = c.color565(60, 140, 225);
  const uint16_t streak = c.color565(150, 205, 250);
  const uint16_t foam = c.color565(240, 248, 255);
  const float ph = static_cast<float>(now) * 0.012f;
  const bool draining = el >= kFlushSweepMs + kFlushHoldMs;
  const int32_t front = flushFrontX(now);
  const int32_t level =
      draining ? static_cast<int32_t>(static_cast<float>(h) *
                                      static_cast<float>(el - kFlushSweepMs - kFlushHoldMs) /
                                      static_cast<float>(kFlushDrainMs))
               : 0;
  for (int32_t y = 0; y < h; y += 4) {
    if (draining) {
      const int32_t top = level + static_cast<int32_t>(6.0f * sinf(static_cast<float>(y) * 0.05f + ph));
      if (y + 4 <= top) continue;
      c.fillRect(0, y, w, 4, blue);
      if (y < top + 8) c.fillRect(0, y, w, 3, foam);
      continue;
    }
    int32_t fx = front + static_cast<int32_t>(14.0f * sinf(static_cast<float>(y) * 0.05f + ph));
    if (fx >= w) continue;
    const int32_t x0 = fx < 0 ? 0 : fx;
    c.fillRect(x0, y, w - x0, 4, blue);
    if (fx >= 0) c.fillRect(fx, y, 5, 4, foam);
    if (((y / 4) + static_cast<int32_t>(now / 120)) % 4 == 0) {
      const int32_t sx = (fx + 18 > 0 ? fx + 18 : 0);
      c.fillRect(sx, y + 1, 36, 2, streak);
    }
  }
  // Bubbles riding the front.
  for (int i = 0; i < 7; ++i) {
    const int32_t by = (i * 57 + static_cast<int32_t>(el / 6)) % h;
    const int32_t bx = front + 20 + (i * 23) % 70;
    if (!draining && bx > 0 && bx < w) {
      c.drawCircle(bx, by, 3 + i % 3, foam);
    }
  }
}

// Sunrise/sunset for Tokyo (35.68N, 139.77E) from the day of year, then a
// phase: 0 day, 1 orange glow, 2 deep dusk, 3 night (mirrored at sunrise).
static float computeSkyPhase(const tm& local) {
  const float kPi = 3.14159265f;
  const float lat = 35.68f * kPi / 180.0f;
  const float doy = static_cast<float>(local.tm_yday + 1);
  const float b = 2.0f * kPi * (doy - 81.0f) / 364.0f;
  const float eqTime = 9.87f * sinf(2.0f * b) - 7.53f * cosf(b) - 1.5f * sinf(b);
  const float decl = 23.44f * kPi / 180.0f * sinf(2.0f * kPi * (doy - 81.0f) / 365.0f);
  float c = (sinf(-0.833f * kPi / 180.0f) - sinf(lat) * sinf(decl)) / (cosf(lat) * cosf(decl));
  c = c > 1.0f ? 1.0f : (c < -1.0f ? -1.0f : c);
  const float halfDay = acosf(c) * 180.0f / kPi * 4.0f;  // minutes
  const float noon = 720.0f - 4.0f * 139.77f - eqTime + 540.0f;
  const float sunrise = noon - halfDay;
  const float sunset = noon + halfDay;
  const float minute = static_cast<float>(local.tm_hour * 60 + local.tm_min) + local.tm_sec / 60.0f;
  auto lerp = [](float v, float a, float b2, float p0, float p1) {
    return p0 + (p1 - p0) * (v - a) / (b2 - a);
  };
  if (minute >= noon) {
    const float e = minute - sunset;
    if (e <= -120.0f) return 0.0f;
    if (e <= -30.0f) return lerp(e, -120.0f, -30.0f, 0.0f, 1.0f);
    if (e <= 30.0f) return lerp(e, -30.0f, 30.0f, 1.0f, 2.0f);
    if (e <= 90.0f) return lerp(e, 30.0f, 90.0f, 2.0f, 3.0f);
    return 3.0f;
  }
  const float m = minute - sunrise;
  if (m <= -90.0f) return 3.0f;
  if (m <= -30.0f) return lerp(m, -90.0f, -30.0f, 3.0f, 2.0f);
  if (m <= 30.0f) return lerp(m, -30.0f, 30.0f, 2.0f, 1.0f);
  if (m <= 120.0f) return lerp(m, 30.0f, 120.0f, 1.0f, 0.0f);
  return 0.0f;
}

void MoonClockView::drawSky(bool night, int season, float illum, unsigned long now) {
  struct Key {
    float minute;
    uint8_t tr, tg, tb, br, bg, bb;
  };
  const Key dayKey = skyGrey_ ? Key{0.0f, 118, 132, 150, 118, 132, 150} : Key{0.0f, 135, 195, 235, 135, 195, 235};
  const Key keys[4] = {dayKey,
                       {1.0f, 95, 115, 175, 255, 160, 70},   // 17:00 orange sunset
                       {2.0f, 45, 45, 100, 235, 105, 60},    // 18:00 deep dusk
                       {3.0f, 8, 12, 30, 8, 12, 30}};        // 19:00 night
  float starFade = 1.0f;
  if (skyPhase_ > 0.0f && skyPhase_ < 3.0f) {
    int i = 0;
    while (i < 2 && skyPhase_ >= keys[i + 1].minute) {
      ++i;
    }
    const float t = skyPhase_ - keys[i].minute;
    auto mix = [t](uint8_t a, uint8_t b) { return static_cast<int>(a + (b - a) * t + 0.5f); };
    const int h = canvas_.height();
    const int strip = 4;
    for (int y = 0; y < h; y += strip) {
      const float v = static_cast<float>(y) / static_cast<float>(h);
      auto grad = [&](uint8_t ta, uint8_t tb, uint8_t ba, uint8_t bb2) {
        const int top = mix(ta, tb);
        const int bot = mix(ba, bb2);
        return static_cast<uint8_t>(top + (bot - top) * v);
      };
      canvas_.fillRect(0, y, canvas_.width(), strip,
                       canvas_.color565(grad(keys[i].tr, keys[i + 1].tr, keys[i].br, keys[i + 1].br),
                                        grad(keys[i].tg, keys[i + 1].tg, keys[i].bg, keys[i + 1].bg),
                                        grad(keys[i].tb, keys[i + 1].tb, keys[i].bb, keys[i + 1].bb)));
    }
    starFade = skyPhase_ < 2.5f ? 0.0f : 0.4f + 1.2f * (skyPhase_ - 2.5f);
  } else if (!night) {
    canvas_.fillSprite(skyGrey_ ? canvas_.color565(118, 132, 150) : canvas_.color565(135, 195, 235));
  } else {
    canvas_.fillSprite(canvas_.color565(8, 12, 30));
  }
  if (night && starFade > 0.0f) {
    if (!gStarsReady) {
      initStars();
    }
    // Many stars at new moon, few at full moon.
    const int count = 40 + static_cast<int>((1.0f - illum) * 120.0f + 0.5f);
    for (int i = 0; i < count && i < kMaxStars; ++i) {
      const Star& s = gStars[i];
      const float k = (0.25f + 0.75f * twinkle(now, i)) * starFade;
      const uint16_t color = scaledColor(canvas_, 250, 250, 255, k);
      const int32_t sx = layoutX(s.x);
      const int32_t sy = layoutY(s.y);
      if (s.size == 2) {
        canvas_.fillCircle(sx, sy, 1, color);
        canvas_.drawPixel(sx + 2, sy, color);
        canvas_.drawPixel(sx - 2, sy, color);
        canvas_.drawPixel(sx, sy + 2, color);
        canvas_.drawPixel(sx, sy - 2, color);
      } else {
        canvas_.fillRect(sx, sy, 2, 2, color);
      }
    }
    if (season >= 0) {
      drawSeasonConstellations(season, now);
    }
  }
  if (!sunny_) {
    drawClouds();
  }
}

void MoonClockView::drawSeasonConstellations(int season, unsigned long now) {
  const SkyConstellation* set = kWinterConstellations;
  int count = kWinterConstellationCount;
  switch (season) {
    case kSeasonSpring:
      set = kSpringConstellations;
      count = kSpringConstellationCount;
      break;
    case kSeasonSummer:
      set = kSummerConstellations;
      count = kSummerConstellationCount;
      break;
    case kSeasonAutumn:
      set = kAutumnConstellations;
      count = kAutumnConstellationCount;
      break;
    default:
      break;
  }
  int base = 200;
  for (int i = 0; i < count; ++i) {
    drawConstellationSet(canvas_, set[i], base, now);
    base += 16;
  }
}

void MoonClockView::drawClouds() {
  const uint16_t cloud = canvas_.color565(240, 244, 248);
  canvas_.fillEllipse(layoutX(100), layoutY(70), 30, 12, cloud);
  canvas_.fillEllipse(layoutX(150), layoutY(52), 38, 14, cloud);
  canvas_.fillEllipse(layoutX(280), layoutY(80), 28, 11, cloud);
}

void MoonClockView::drawTree(int season) {
  const int32_t kBaseX = layoutX(345);
  const int32_t kBaseY = layoutY(350);
  const uint16_t bark = canvas_.color565(105, 72, 48);
  canvas_.fillRect(kBaseX - 4, kBaseY - 54, 8, 54, bark);

  if (season == kTreePlum) {
    // Plum: bare branches with small deep-pink blossoms.
    bloomR_ = 3;
    bloomColor_ = canvas_.color565(235, 100, 140);
    drawBranch(kBaseX, kBaseY - 50, 0.0f, 34.0f, 5, true);
  } else if (season == kSeasonSpring) {
    // Sakura: bare-looking branches with blossoms at the tips.
    bloomR_ = 6;
    bloomColor_ = canvas_.color565(255, 183, 197);
    drawBranch(kBaseX, kBaseY - 50, 0.0f, 34.0f, 5, true);
  } else if (season == kSeasonWinter) {
    // Winter: leafless branches.
    drawBranch(kBaseX, kBaseY - 50, 0.0f, 34.0f, 5, false);
  } else {
    // Summer: green canopy. Autumn: red and orange canopy.
    struct Blob {
      int32_t dx;
      int32_t dy;
      int32_t r;
      uint16_t color;
    };
    const Blob summer[] = {
        {0, -78, 36, canvas_.color565(60, 150, 70)},
        {-15, -88, 24, canvas_.color565(45, 125, 60)},
        {15, -88, 24, canvas_.color565(80, 170, 85)},
        {0, -66, 22, canvas_.color565(50, 135, 65)},
    };
    const Blob autumn[] = {
        {0, -78, 36, canvas_.color565(215, 95, 45)},
        {-17, -88, 24, canvas_.color565(190, 55, 35)},
        {17, -88, 24, canvas_.color565(235, 150, 55)},
        {0, -66, 22, canvas_.color565(200, 80, 40)},
    };
    const Blob* blobs = season == kSeasonSummer ? summer : autumn;
    for (int i = 0; i < 4; ++i) {
      canvas_.fillCircle(kBaseX + blobs[i].dx, kBaseY + blobs[i].dy, blobs[i].r, blobs[i].color);
    }
  }
}

void MoonClockView::drawBranch(int32_t x, int32_t y, float angle, float length, int depth,
                               bool bloom) {
  const uint16_t bark = canvas_.color565(105, 72, 48);
  if (depth <= 0) {
    if (bloom) {
      canvas_.fillCircle(x, y, bloomR_, bloomColor_);
    }
    return;
  }
  const int32_t x2 = x + static_cast<int32_t>(lroundf(sinf(angle) * length));
  const int32_t y2 = y - static_cast<int32_t>(lroundf(cosf(angle) * length));
  canvas_.drawLine(x, y, x2, y2, bark);
  drawBranch(x2, y2, angle - 0.55f, length * 0.72f, depth - 1, bloom);
  drawBranch(x2, y2, angle + 0.55f, length * 0.72f, depth - 1, bloom);
}

void MoonClockView::drawBattery() {
  // Icon at the top centre: outline, fill proportional to level, nub, and %.
  const int32_t cx = moonCenterX();
  const int32_t top = layoutY(22);
  const int32_t bodyW = 34;
  const int32_t bodyH = 16;
  const int32_t x = cx - (bodyW + 4) / 2;

  const bool known = batteryLevel_ >= 0;
  const int32_t level = known ? (batteryLevel_ > 100 ? 100 : batteryLevel_) : 0;
  const uint16_t frame = canvas_.color565(200, 205, 215);
  uint16_t fill = canvas_.color565(90, 220, 120);
  if (batteryCharging_) {
    fill = canvas_.color565(120, 170, 255);
  } else if (known && level <= 20) {
    fill = canvas_.color565(240, 90, 80);
  }

  canvas_.drawRoundRect(x, top, bodyW, bodyH, 3, frame);
  canvas_.fillRect(x + bodyW, top + bodyH / 4, 3, bodyH / 2, frame);
  const int32_t innerW = bodyW - 4;
  const int32_t filled = known ? innerW * level / 100 : 0;
  if (filled > 0) {
    canvas_.fillRect(x + 2, top + 2, filled, bodyH - 4, fill);
  }

  char text[12];
  if (known) {
    snprintf(text, sizeof(text), "%s%d%%", batteryCharging_ ? "+" : "", static_cast<int>(level));
  } else {
    snprintf(text, sizeof(text), "--%%");
  }
  canvas_.setTextDatum(middle_left);
  canvas_.setFont(&fonts::Font2);
  canvas_.setTextColor(canvas_.color565(235, 240, 238));
  canvas_.drawString(text, x + bodyW + 8, top + bodyH / 2);
  canvas_.setTextDatum(top_left);
}

// Sky colour at vertical position v (0 top .. 1 bottom) for the sky phase, so
// the daytime moon can blend into whatever the sky looks like (blue, orange...).
static void skyColorAt(float phase, bool grey, float v, uint8_t& r, uint8_t& g, uint8_t& b) {
  struct K { float tr, tg, tb, br, bg, bb; };
  const K day = grey ? K{118, 132, 150, 118, 132, 150} : K{135, 195, 235, 135, 195, 235};
  const K keys[4] = {day, {95, 115, 175, 255, 160, 70}, {45, 45, 100, 235, 105, 60}, {8, 12, 30, 8, 12, 30}};
  float p = phase < 0.0f ? 0.0f : (phase > 3.0f ? 3.0f : phase);
  int i = p >= 3.0f ? 2 : static_cast<int>(p);
  const float t = p - static_cast<float>(i);
  auto m = [&](float a0, float a1, float b0, float b1) {
    const float top = a0 + (a1 - a0) * t;
    const float bot = b0 + (b1 - b0) * t;
    return static_cast<uint8_t>(top + (bot - top) * v);
  };
  r = m(keys[i].tr, keys[i + 1].tr, keys[i].br, keys[i + 1].br);
  g = m(keys[i].tg, keys[i + 1].tg, keys[i].bg, keys[i + 1].bg);
  b = m(keys[i].tb, keys[i + 1].tb, keys[i].bb, keys[i + 1].bb);
}

void MoonClockView::renderMoonTexture(int32_t r, float phase, bool night, uint8_t skyR, uint8_t skyG,
                                      uint8_t skyB) {
  (void)skyR;
  (void)skyG;
  (void)skyB;
  const int32_t d = 2 * r + 1;
  constexpr uint16_t kTransparent = 0xF81F;
  // Sun direction in view space: behind the moon at new moon, in front at full;
  // lit from the right while waxing.
  const float lx = sinf(phase);
  const float lz = -cosf(phase);
  const float inv = 1.0f / static_cast<float>(r);
  for (int32_t py = 0; py < d; ++py) {
    // Sky colour behind this row of the moon, so the dark side always matches the background.
    uint8_t sr = 135, sg = 195, sb = 235;
    {
      float v = static_cast<float>(moonTopY_ + py) / static_cast<float>(M5.Display.height());
      v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
      skyColorAt(skyPhase_, skyGrey_, v, sr, sg, sb);
    }
    const float ny = static_cast<float>(r - py) * inv;  // +1 = north (top)
    for (int32_t px = 0; px < d; ++px) {
      const float nx = static_cast<float>(px - r) * inv;
      const float rr = nx * nx + ny * ny;
      if (rr > 1.0f) {
        moonSprite_.drawPixel(px, py, kTransparent);
        continue;
      }
      const float nz = sqrtf(1.0f - rr);
      const float lon = atan2f(nx, nz);
      const float lat = asinf(ny);
      int32_t u = static_cast<int32_t>((lon / 6.2831853f + 0.5f) * kMoonTexW);
      int32_t v = static_cast<int32_t>((0.5f - lat / 3.1415927f) * kMoonTexH);
      if (u < 0) u = 0;
      if (u >= kMoonTexW) u = kMoonTexW - 1;
      if (v < 0) v = 0;
      if (v >= kMoonTexH) v = kMoonTexH - 1;
      const float tex = static_cast<float>(kMoonTex[v * kMoonTexW + u]) / 255.0f;

      const float dot = nx * lx + nz * lz;
      // Soft terminator; earthshine keeps the dark side faintly visible.
      float lit = (dot + 0.06f) / 0.22f;
      if (lit < 0.0f) lit = 0.0f;
      if (lit > 1.0f) lit = 1.0f;
      const float shade = (0.30f + 0.70f * (dot > 0.0f ? dot : 0.0f)) * lit;
      const float albedo = 0.35f + tex * 1.05f;
      if (!night) {
        // Daytime: a pale moon floating in the blue sky. The lit part is
        // blended into the sky colour; the dark side is only a faint ghost.
        const float a = 0.10f + 0.82f * lit * (0.55f + 0.45f * (dot > 0.0f ? dot : 0.0f) * 1.0f);
        const float body = 0.80f + 0.20f * tex;
        const float rr2 = 250.0f * body;
        const float gg2 = 249.0f * body;
        const float bb2 = 242.0f * body;
        const uint8_t r8 = static_cast<uint8_t>(sr * (1.0f - a) + rr2 * a);
        const uint8_t g8 = static_cast<uint8_t>(sg * (1.0f - a) + gg2 * a);
        const uint8_t b8 = static_cast<uint8_t>(sb * (1.0f - a) + bb2 * a);
        uint16_t dc = moonSprite_.color565(r8, g8, b8);
        if (dc == kTransparent) dc = 0xF81E;
        moonSprite_.drawPixel(px, py, dc);
        continue;
      }
      // Lit part: moon colour; unlit part: the sky itself plus a faint earthshine.
      const float k = (0.30f + 0.70f * (dot > 0.0f ? dot : 0.0f)) * albedo;
      const float earth = 0.07f + tex * 0.10f;
      float rch = sr * (1.0f - lit) + 242.0f * k * lit + 26.0f * earth * (1.0f - lit);
      float gch = sg * (1.0f - lit) + 236.0f * k * lit + 32.0f * earth * (1.0f - lit);
      float bch = sb * (1.0f - lit) + 214.0f * k * lit + 52.0f * earth * (1.0f - lit);
      if (rch > 255.0f) rch = 255.0f;
      if (gch > 255.0f) gch = 255.0f;
      if (bch > 255.0f) bch = 255.0f;
      uint16_t color = moonSprite_.color565(static_cast<uint8_t>(rch), static_cast<uint8_t>(gch),
                                            static_cast<uint8_t>(bch));
      if (color == kTransparent) color = 0xF81E;
      moonSprite_.drawPixel(px, py, color);
    }
  }
}

void MoonClockView::drawMoon(int32_t cx, int32_t cy, int32_t r, float ageDays, bool night) {
  const float phase = 2.0f * 3.14159265f * ageDays / static_cast<float>(kSynodicDays);
  const int32_t d = 2 * r + 1;
  if (!moonSpriteReady_) {
    moonSprite_.setPsram(true);
    moonSprite_.setColorDepth(16);
    moonSpriteReady_ = moonSprite_.createSprite(d, d) != nullptr;
    moonKey_ = -1;
  }
  if (moonSpriteReady_) {
    // Re-render when the phase has moved by ~1/96 of a day... quantised to 15 min.
    const int32_t key = static_cast<int32_t>(ageDays * 96.0f);
    uint8_t sr = 135, sg = 195, sb = 235;
    skyColorAt(skyPhase_, skyGrey_, static_cast<float>(cy) / static_cast<float>(M5.Display.height()), sr, sg, sb);
    // Quantise the sky colour so the moon is only re-rendered when it visibly changes.
    const uint32_t skyKey = ((static_cast<uint32_t>(sr) >> 3) << 10 | (static_cast<uint32_t>(sg) >> 3) << 5 | (static_cast<uint32_t>(sb) >> 3));
    if (key != moonKey_ || night != moonNight_ || skyKey != moonSkyKey_) {
      moonKey_ = key;
      moonNight_ = night;
      moonSkyKey_ = skyKey;
      moonTopY_ = cy - r;
      renderMoonTexture(r, phase, night, sr, sg, sb);
    }
    moonSprite_.pushSprite(&canvas_, cx - r, cy - r, static_cast<uint16_t>(0xF81F));
    return;
  }

  // Fallback: flat disc if the sprite could not be allocated.
  const float t = -cosf(phase);
  const bool waxing = ageDays < static_cast<float>(kSynodicDays) / 2.0f;
  const uint16_t darkColor = canvas_.color565(24, 27, 38);
  const uint16_t litColor = canvas_.color565(242, 236, 214);
  canvas_.fillCircle(cx, cy, r, darkColor);
  for (int32_t dy = -r; dy <= r; ++dy) {
    const float half = sqrtf(static_cast<float>(r * r - dy * dy));
    const float x1 = waxing ? -t * half : -half;
    const float x2 = waxing ? half : t * half;
    const int32_t ix1 = static_cast<int32_t>(lroundf(x1));
    const int32_t ix2 = static_cast<int32_t>(lroundf(x2));
    if (ix2 >= ix1) {
      canvas_.drawFastHLine(cx + ix1, cy + dy, ix2 - ix1 + 1, litColor);
    }
  }
}

void MoonClockView::drawHeart(int32_t cx, int32_t cy, uint16_t color) {
  canvas_.fillCircle(cx - 3, cy - 2, 3, color);
  canvas_.fillCircle(cx + 3, cy - 2, 3, color);
  canvas_.fillTriangle(cx - 6, cy - 1, cx + 6, cy - 1, cx, cy + 7, color);
}

void MoonClockView::bodyScale(float& sw, float& sh, float& ratio) const {
  ratio = excessKcal_ / 2000.0f;
  if (ratio > 1.0f) ratio = 1.0f;
  if (ratio < 0.0f) ratio = 0.0f;
  sw = 1.0f + 0.35f * ratio;
  sh = 1.0f + 0.90f * ratio;
}

void MoonClockView::setSteps(uint32_t steps, bool valid) {
  stepsValid_ = valid;
  todaySteps_ = steps;
  if (!valid) {
    return;
  }
  if (!stepsInit_) {
    stepsInit_ = true;
    lastSteps_ = steps;
    bodyDirty_ = true;
    return;
  }
  if (steps < lastSteps_) {  // new day: counter restarted
    lastSteps_ = steps;
    bodyDirty_ = true;
    return;
  }
  if (steps > lastSteps_) {
    const float burn = static_cast<float>(steps - lastSteps_) * (100.0f / 300.0f);
    // Walking cheers Clawd up: +1 mood per 200 steps.
    mood_ += static_cast<float>(steps - lastSteps_) / 200.0f;
    if (mood_ > 100.0f) mood_ = 100.0f;
    lastSteps_ = steps;
    excessKcal_ -= burn;
    if (excessKcal_ < 0.0f) excessKcal_ = 0.0f;
    bodyDirty_ = true;
  }
}

namespace {
constexpr int kSweetCount = 6;
constexpr int kSweetKcal[kSweetCount] = {350, 150, 100, 400, 100, 100};
}  // namespace

void MoonClockView::triggerSweets(unsigned long now) {
  if (!active_ || sleeping_) {
    return;
  }
  int spawned = 0;
  for (Sweet& sw : sweets_) {
    if (spawned >= 1) break;
    if (sw.active) continue;
    sw.active = true;
    sw.type = static_cast<uint8_t>(nextRandom() % kSweetCount);
    sw.x = static_cast<float>(moonCenterX() - 48) + randomRange(0.0f, 96.0f);
    sw.y = -16.0f;
    sw.vy = randomRange(95.0f, 135.0f);
    sw.spawnMs = now + static_cast<unsigned long>(spawned) * 500UL;
    ++spawned;
  }
  lastSweetMs_ = now;
  Serial.printf("[moon] sweets x%d\n", spawned);
}

void MoonClockView::updateSweets(unsigned long now) {
  const float dt = lastSweetMs_ == 0 ? 0.0f : static_cast<float>(now - lastSweetMs_) / 1000.0f;
  lastSweetMs_ = now;
  const float landY = static_cast<float>(hopGroundY()) - 10.0f;
  for (Sweet& sw : sweets_) {
    if (!sw.active || now < sw.spawnMs) {
      continue;
    }
    sw.y += sw.vy * dt;
    if (sw.y > landY) {
      sw.y = landY;
    }
    // Eaten when it touches Clawd's body.
    const float sx = sw.x;
    const float sy = sw.y;
    const float left = static_cast<float>(charX_) + 32.0f - static_cast<float>(charW_) * 0.5f + 4.0f;
    const float right = left + static_cast<float>(charW_) - 8.0f;
    const float top = static_cast<float>(charTop_);
    const float bottom = top + static_cast<float>(charH_);
    if (sx >= left - 6.0f && sx <= right + 6.0f && sy >= top - 6.0f && sy <= bottom + 4.0f) {
      sw.active = false;
      const int kcal = kSweetKcal[sw.type % kSweetCount];
      excessKcal_ += static_cast<float>(kcal);
      if (excessKcal_ > 3000.0f) excessKcal_ = 3000.0f;
      bodyDirty_ = true;
      sweetKcalToday_ += static_cast<float>(kcal);
      if (lastUnixValid_) lastSweetUnix_ = lastUnix_;
      if (sweetKcalToday_ < 350.0f) {
        mood_ = mood_ + 6.0f > 100.0f ? 100.0f : mood_ + 6.0f;
      }
      if ((poopDueMs_ == 0 || poopDueMs_ - now > 1500000UL) && nextRandom() % 100 < 30) {
        poopDueMs_ = now + static_cast<unsigned long>(randomRange(8.0f, 20.0f) * 60000.0f);
      }
      careDirty_ = true;
      eatMs_ = now;
      popupMs_ = now;
      popupKcal_ = kcal;
      cheerStartMs_ = now;
      cheerUntilMs_ = now + 1300;
      Serial.printf("[moon] ate sweet=%d +%dkcal excess=%.0f\n", sw.type, kcal, excessKcal_);
    }
  }
}

void MoonClockView::drawSweets(unsigned long now) {
  for (const Sweet& sw : sweets_) {
    if (!sw.active || now < sw.spawnMs) {
      continue;
    }
    drawSweet(sw.type, static_cast<int32_t>(sw.x), static_cast<int32_t>(sw.y));
  }
}

void MoonClockView::drawSweet(int type, int32_t x, int32_t y) {
  M5Canvas& c = canvas_;
  switch (type) {
    case 0: {  // shortcake
      c.fillRect(x - 11, y - 2, 22, 11, c.color565(255, 244, 225));
      c.fillRect(x - 11, y + 2, 22, 2, c.color565(255, 150, 160));
      c.fillRect(x - 11, y + 8, 22, 2, c.color565(210, 160, 110));
      c.fillRect(x - 11, y - 3, 22, 2, c.color565(255, 255, 255));
      c.fillCircle(x, y - 6, 4, c.color565(225, 30, 55));
      c.drawPixel(x - 1, y - 7, c.color565(255, 200, 200));
      c.fillRect(x - 1, y - 11, 3, 2, c.color565(60, 160, 70));
      break;
    }
    case 1: {  // candy
      c.fillTriangle(x - 13, y - 6, x - 13, y + 6, x - 5, y, c.color565(255, 190, 215));
      c.fillTriangle(x + 13, y - 6, x + 13, y + 6, x + 5, y, c.color565(255, 190, 215));
      c.fillCircle(x, y, 7, c.color565(235, 60, 130));
      c.drawLine(x - 4, y - 5, x + 4, y + 5, c.color565(255, 235, 245));
      c.drawLine(x - 1, y - 6, x + 6, y + 3, c.color565(255, 235, 245));
      break;
    }
    case 2: {  // jelly
      c.fillRoundRect(x - 8, y - 6, 16, 14, 4, c.color565(90, 205, 150));
      c.fillRect(x - 9, y + 6, 18, 3, c.color565(235, 235, 240));
      c.fillRect(x - 5, y - 4, 2, 6, c.color565(200, 250, 225));
      c.fillCircle(x, y - 8, 2, c.color565(225, 30, 55));
      break;
    }
    case 3: {  // donut
      c.fillArc(x, y, 3, 10, 0, 360, c.color565(215, 155, 85));
      c.fillArc(x, y, 3, 8, 195, 345, c.color565(250, 130, 175));
      c.drawPixel(x - 5, y - 5, c.color565(255, 255, 255));
      c.drawPixel(x + 3, y - 6, c.color565(255, 240, 90));
      c.drawPixel(x + 6, y - 3, c.color565(120, 220, 255));
      c.drawPixel(x - 2, y - 7, c.color565(120, 255, 150));
      break;
    }
    case 4: {  // senbei (rice cracker)
      c.fillCircle(x, y, 9, c.color565(205, 150, 85));
      c.drawCircle(x, y, 9, c.color565(150, 100, 55));
      c.fillRect(x - 9, y - 2, 18, 5, c.color565(40, 55, 45));
      c.drawPixel(x - 4, y - 6, c.color565(240, 200, 140));
      c.drawPixel(x + 3, y + 6, c.color565(240, 200, 140));
      break;
    }
    default: {  // apple
      c.fillCircle(x - 3, y, 7, c.color565(220, 40, 45));
      c.fillCircle(x + 3, y, 7, c.color565(220, 40, 45));
      c.drawPixel(x - 5, y - 3, c.color565(255, 170, 170));
      c.fillRect(x, y - 9, 2, 4, c.color565(110, 70, 40));
      c.fillTriangle(x + 2, y - 8, x + 9, y - 10, x + 5, y - 4, c.color565(70, 170, 70));
      break;
    }
  }
}

// Pets 1..7, 10..15 and 16..31 use the generic 64x45 palette images (8 and 9 are the jacket pets).
static const ExtraPet* extraPetOf(int pet) {
  if (pet >= 1 && pet <= kExtraPetCount) return &kExtraPets[pet - 1];
  if (pet >= 10 && pet < 10 + kExtraPet2Count) return &kExtraPets2[pet - 10];
  if (pet >= 16 && pet < 16 + kExtraPet3Count) return &kExtraPets3[pet - 16];
  return nullptr;
}

bool MoonClockView::petSprite(int id, PetSprite& out) const {
  if (id == 0) {
    out = {nullptr, nullptr, kClawdPixels, kClawdWidth, kClawdHeight};
    return true;
  }
  if (id == 8 || id == 9) {
    out = {kHeroIdx[id - 8][0], kHeroPal[id - 8][0], nullptr, kHeroW, kHeroH};
    return true;
  }
  const ExtraPet* e = extraPetOf(id);
  if (e == nullptr) return false;
  out = {e->idx, e->pal, nullptr, kClawdWidth, kClawdHeight};
  return true;
}

void MoonClockView::drawCharacter(unsigned long now, int32_t x, int32_t groundY,
                                  float hopProgress, bool facingLeft) {
  const bool dizzy = now < dizzyUntilMs_;
  const bool cheer = !dizzy && now < cheerUntilMs_;

  // Out for a walk: slide off to the right, stay away, then slide back in.
  if (outingPhase_ == 2) {
    charX_ = -1000;  // nobody to stroke
    return;
  }
  if (outingPhase_ == 1 || outingPhase_ == 3) {
    float t = static_cast<float>(now - outingMs_) / 1600.0f;
    if (t > 1.0f) t = 1.0f;
    const float away = outingPhase_ == 1 ? t * t : (1.0f - t) * (1.0f - t);
    x += static_cast<int32_t>(static_cast<float>(M5.Display.width() - x) * away);
  }

  // Blue robot (pet 2): turns into a car and back every minute, with a puff of smoke.
  const bool isRobot = shownPet() == 2 && !sleeping_;
  bool robotCar = false;
  bool robotPuff = false;
  int robotFrame = 0;
  if (isRobot) {
    const unsigned long period = petOverride_ == 2 ? 5000UL : 60000UL;  // test mode: 5 s
    const unsigned long phase = now / period;
    if (robotPhase_ == 0xFFFFFFFFUL) robotPhase_ = phase;
    if (phase != robotPhase_) {
      robotPhase_ = phase;
      robotPuffUntilMs_ = now + 700;
    }
    robotCar = (phase & 1UL) != 0;
    robotPuff = now < robotPuffUntilMs_;
    if (robotPuff) {
      robotFrame = 2;
    } else if (robotCar) {
      robotFrame = ((now / 250) % 2 == 0) ? 3 : 4;  // exhaust puffs
    } else {
      robotFrame = (cheer || (hopProgress > 0.2f && hopProgress < 0.8f)) ? 1 : 0;  // arms up in the air
    }
  }

  float sw = 1.0f;
  float sh = 1.0f;
  float ratio = 0.0f;
  bodyScale(sw, sh, ratio);
  // Chewing wobble right after eating.
  if (now - eatMs_ < 900 && eatMs_ != 0) {
    sh *= 1.0f + 0.06f * sinf(static_cast<float>(now - eatMs_) * 0.03f);
  }

  float heightPx = kHopHeightPx * (1.0f - 0.55f * ratio);
  if (sick_) {
    heightPx *= 0.35f;
  } else if (mood_ < 20.0f) {
    heightPx *= 0.7f;
  }
  if (cheer) {
    heightPx *= 1.7f;
  } else if (dizzy) {
    heightPx *= 0.25f;
  }
  if (isRobot && robotCar && !robotPuff) {
    heightPx = 0.0f;  // a car drives in a straight line, it does not jump
  }
  float lift = 4.0f * heightPx * hopProgress * (1.0f - hopProgress);
  if (liftOverride_ >= 0.0f) lift = liftOverride_;
  const int32_t wobble =
      dizzy ? static_cast<int32_t>(lroundf(sinf(static_cast<float>(now) * 0.02f) * 4.0f)) : 0;
  x += wobble;
  if (sleeping_) {
    x = (hopMinX() + hopMaxX()) / 2;  // asleep: stays put, no hopping
    lift = 0.0f;
  }
  if (flushMs_ != 0) {
    const unsigned long el = now - flushMs_;
    if (el < kFlushSweepMs + kFlushHoldMs) {
      // The wave front pushes Clawd along to the left.
      const int32_t fx = flushFrontX(now);
      if (x + kClawdWidth / 2 > fx - 22) {
        x = fx - 22 - kClawdWidth / 2;
        lift += 5.0f + 5.0f * sinf(static_cast<float>(now) * 0.02f);
      }
    } else if (el < kFlushSweepMs + kFlushHoldMs + 450) {
      const float p = static_cast<float>(el - kFlushSweepMs - kFlushHoldMs) / 450.0f;
      lift += (1.0f - p) * (1.0f - p) * 150.0f;  // drops back in from the top
    }
  }

  // Evolution egg (and the smoke while it hatches).
  if (hatchMs_ != 0) {
    const unsigned long el = now - hatchMs_;
    if (el >= 500 && (egg_ || eggPreview_)) {
      if (egg_) {
        petIdx_ = nextPet_;
        egg_ = false;
        careDirty_ = true;
      }
      eggPreview_ = false;
      medMs_ = now;  // sparkles
    }
    if (el >= 1100) hatchMs_ = 0;
  }
  const bool puffNow = hatchMs_ != 0 && now - hatchMs_ >= 500;
  if (egg_ || eggPreview_ || puffNow) {
    const int32_t ex = (hopMinX() + hopMaxX()) / 2;
    const int32_t cxE = ex + kClawdWidth / 2;
    charX_ = ex;
    charTop_ = groundY - kClawdHeight;
    charW_ = kClawdWidth;
    charH_ = kClawdHeight;
    canvas_.fillEllipse(cxE, groundY + 2, 22, 4, canvas_.color565(40, 42, 52));
    if (puffNow) {
      const uint8_t* pidx = kRobotIdx[2];
      const uint16_t* ppal = kRobotPal[2];
      for (int32_t row = 0; row < kClawdHeight; ++row) {
        for (int32_t col = 0; col < kClawdWidth; ++col) {
          const uint8_t ix = pidx[row * kClawdWidth + col];
          if (ix != 0) canvas_.drawPixel(ex + col, groundY - kClawdHeight + row, ppal[ix]);
        }
      }
    } else {
      // The egg rocks gently; it shakes harder just before hatching.
      const bool shaking = hatchMs_ != 0;
      const float amp = shaking ? 3.0f : 1.5f;
      const int32_t sway = static_cast<int32_t>(lroundf(sinf(static_cast<float>(now) * (shaking ? 0.06f : 0.004f)) * amp));
      const int32_t ey = groundY - 21;
      const int32_t exc = cxE + sway;
      canvas_.fillEllipse(exc, ey, 15, 20, canvas_.color565(250, 240, 214));
      canvas_.fillEllipse(exc, ey + 5, 15, 15, canvas_.color565(250, 240, 214));
      canvas_.fillCircle(exc - 6, ey - 4, 3, canvas_.color565(150, 205, 175));
      canvas_.fillCircle(exc + 5, ey + 2, 4, canvas_.color565(240, 170, 170));
      canvas_.fillCircle(exc - 3, ey + 11, 3, canvas_.color565(160, 190, 235));
      canvas_.fillCircle(exc + 4, ey - 10, 2, canvas_.color565(240, 200, 120));
      canvas_.drawEllipse(exc, ey, 15, 20, canvas_.color565(150, 130, 100));
      canvas_.fillEllipse(exc - 6, ey - 12, 3, 5, canvas_.color565(255, 255, 250));  // shine
    }
    return;
  }

  if (shownPet() == 8 || shownPet() == 9) {
    drawHero(now, shownPet() - 8, x, groundY, lift, hopProgress, facingLeft, cheer, dizzy);
    return;
  }

  if (sleeping_) {
    const int32_t sleepTop = groundY - kClawdHeight - static_cast<int32_t>(lroundf(lift));
    charX_ = x;
    charTop_ = sleepTop;
    charW_ = kClawdWidth;
    charH_ = kClawdHeight;
    canvas_.fillEllipse(x + kClawdWidth / 2, groundY + 2, 28, 4, canvas_.color565(40, 42, 52));
    // zZ animation: nothing, z, zz, zzz, then around again (0.7 s per frame).
    const int frame = static_cast<int>((now / 700) % kSleepFrames);
    const uint8_t* sidx = kSleepIdx[frame];
    const uint16_t* spal = kSleepPal[frame];
    for (int32_t row = 0; row < kClawdHeight; ++row) {
      for (int32_t col = 0; col < kClawdWidth; ++col) {
        const uint8_t ix = sidx[row * kClawdWidth + col];
        if (ix != 0) {
          canvas_.drawPixel(x + col, sleepTop + row, spal[ix]);
        }
      }
    }
    return;
  }

  const int32_t dw = static_cast<int32_t>(lroundf(kClawdWidth * sw));
  const int32_t dh = static_cast<int32_t>(lroundf(kClawdHeight * sh));
  const int32_t left = x + kClawdWidth / 2 - dw / 2;
  const int32_t top = groundY - dh - static_cast<int32_t>(lroundf(lift));
  charX_ = x;
  charTop_ = top;
  charW_ = dw;
  charH_ = dh;

  // Ground shadow shrinks as the character rises.
  int32_t shadowRx = static_cast<int32_t>(26.0f * sw) - static_cast<int32_t>(lift * 0.2f);
  if (shadowRx < 8) shadowRx = 8;
  canvas_.fillEllipse(x + kClawdWidth / 2, groundY + 2, shadowRx, 4, canvas_.color565(40, 42, 52));

  // Clawd image scaled (nearest) and rounded off as it gets heavier.
  const uint8_t shown = shownPet();
  const ExtraPet* pet = extraPetOf(shown);
  const uint8_t* petIdx = pet != nullptr ? (isRobot ? kRobotIdx[robotFrame] : pet->idx) : nullptr;
  const uint16_t* petPal = pet != nullptr ? (isRobot ? kRobotPal[robotFrame] : pet->pal) : nullptr;
  // The car picture faces left, so it is mirrored the other way round.
  const bool mirrorSprite = (isRobot && robotCar && !robotPuff) ? !facingLeft : facingLeft;
  const bool mask = ratio > 0.4f && pet == nullptr;
  const bool tinted = mood_ < 40.0f || mood_ >= 60.0f;
  const float expo = 12.0f - (ratio - 0.4f) / 0.6f * 10.0f;  // 12 .. 2
  for (int32_t dy = 0; dy < dh; ++dy) {
    const int32_t srow = dy * kClawdHeight / dh;
    const float v = (static_cast<float>(dy) + 0.5f) / static_cast<float>(dh) * 2.0f - 1.0f;
    for (int32_t dx = 0; dx < dw; ++dx) {
      int32_t scol = dx * kClawdWidth / dw;
      if (mirrorSprite) {
        scol = kClawdWidth - 1 - scol;
      }
      uint16_t pixel;
      if (pet == nullptr) {
        pixel = kClawdPixels[srow * kClawdWidth + scol];
      } else {
        const uint8_t ix = petIdx[srow * kClawdWidth + scol];
        pixel = ix == 0 ? 0xFFFF : petPal[ix];
      }
      if (pixel == 0xFFFF) {
        continue;
      }
      if (mask) {
        const float u = (static_cast<float>(dx) + 0.5f) / static_cast<float>(dw) * 2.0f - 1.0f;
        if (powf(fabsf(u), expo) + powf(fabsf(v), expo) > 1.0f) {
          continue;
        }
      }
      uint16_t shown = pixel;
      if (tinted) {
        careMoodTint(pixel, shown);
      }
      canvas_.drawPixel(left + dx, top + dy, shown);
    }
  }

  if (pet == nullptr) {  // outfits are drawn for Clawd only
    drawOutfit(now, left, top, sw, sh, facingLeft, !cheer && !dizzy);
  }

  // Popup showing the calories just eaten.
  if (popupMs_ != 0 && now - popupMs_ < 1400) {
    const float t = static_cast<float>(now - popupMs_) / 1400.0f;
    char text[16];
    snprintf(text, sizeof(text), "+%dkcal", popupKcal_);
    canvas_.setTextDatum(middle_center);
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(canvas_.color565(255, 190, 90));
    canvas_.drawString(text, x + kClawdWidth / 2, top - 14 - static_cast<int32_t>(t * 22.0f));
    canvas_.setTextDatum(top_left);
  }

  if (!cheer && !dizzy) {
    return;
  }

  // Eye overlays: paint the eye boxes with the body colour, then draw the mood.
  uint16_t body = pet != nullptr ? pet->body : 0xDB29;
  if (tinted) {
    careMoodTint(body, body);
  }
  const uint16_t eye = pet != nullptr ? pet->eyeColor : (mood_ < 20.0f ? 0xFFFF : 0x18A2);
  struct Box { int32_t x0, y0, x1, y1; };
  Box boxes[2] = {
      {kClawdEyeLX0, kClawdEyeLY0, kClawdEyeLX1, kClawdEyeLY1},
      {kClawdEyeRX0, kClawdEyeRY0, kClawdEyeRX1, kClawdEyeRY1}};
  if (pet != nullptr) {
    for (int e = 0; e < 2; ++e) {
      boxes[e] = {pet->eye[e][0], pet->eye[e][1], pet->eye[e][2], pet->eye[e][3]};
    }
  }
  for (int e = 0; e < 2; ++e) {
    if (isRobot && (robotCar || robotPuff)) {
      break;  // the car and the puff have no eyes to repaint
    }
    int32_t bx0 = boxes[e].x0;
    int32_t bx1 = boxes[e].x1;
    if (facingLeft) {
      const int32_t m0 = kClawdWidth - 1 - bx1;
      const int32_t m1 = kClawdWidth - 1 - bx0;
      bx0 = m0;
      bx1 = m1;
    }
    const int32_t sx = left + static_cast<int32_t>(lroundf(bx0 * sw));
    const int32_t sy = top + static_cast<int32_t>(lroundf(boxes[e].y0 * sh));
    int32_t w = static_cast<int32_t>(lroundf((bx1 - bx0 + 1) * sw));
    int32_t h = static_cast<int32_t>(lroundf((boxes[e].y1 - boxes[e].y0 + 1) * sh));
    if (w < 3) w = 3;
    if (h < 3) h = 3;
    canvas_.fillRect(sx - 1, sy - 1, w + 2, h + 2, body);
    const int32_t ecx = sx + w / 2;
    const int32_t ecy = sy + h / 2;
    if (cheer) {
      // Happy "^ ^" eyes.
      canvas_.drawLine(sx, sy + h - 1, ecx, sy, eye);
      canvas_.drawLine(ecx, sy, sx + w - 1, sy + h - 1, eye);
      canvas_.drawLine(sx, sy + h, ecx, sy + 1, eye);
      canvas_.drawLine(ecx, sy + 1, sx + w - 1, sy + h, eye);
    } else {
      // Spinning swirl: dots orbiting with a shrinking radius.
      const float base = static_cast<float>(now) * 0.016f * (e == 0 ? 1.0f : -1.0f);
      for (int k = 0; k < 9; ++k) {
        const float ang = base + static_cast<float>(k) * 0.75f;
        const float rad = (0.6f + static_cast<float>(k) * 0.33f) * sw;
        canvas_.drawPixel(ecx + static_cast<int32_t>(lroundf(cosf(ang) * rad)),
                          ecy + static_cast<int32_t>(lroundf(sinf(ang) * rad)), eye);
      }
    }
  }

  const int32_t headX = x + kClawdWidth / 2;
  if (cheer) {
    const float t = static_cast<float>(now - cheerStartMs_) / 1800.0f;
    const uint16_t heart = canvas_.color565(255, 105, 150);
    for (int k = 0; k < 3; ++k) {
      float tk = t * 1.6f - static_cast<float>(k) * 0.22f;
      if (tk < 0.0f || tk > 1.0f) continue;
      const int32_t hx = headX + (k - 1) * 22 + static_cast<int32_t>(sinf(tk * 6.0f + k) * 4.0f);
      const int32_t hy = top - 4 - static_cast<int32_t>(tk * 34.0f);
      drawHeart(hx, hy, heart);
    }
  } else {
    // Stars circling above the head.
    const float base = static_cast<float>(now) * 0.012f;
    for (int k = 0; k < 3; ++k) {
      const float ang = base + static_cast<float>(k) * 2.094f;
      const int32_t sxx = headX + static_cast<int32_t>(lroundf(cosf(ang) * 24.0f));
      const int32_t syy = top - 6 + static_cast<int32_t>(lroundf(sinf(ang) * 6.0f));
      canvas_.fillCircle(sxx, syy, 2, canvas_.color565(255, 235, 110));
    }
  }
}

// Special pets (red / purple jacket): 8 expressions chosen from the pet's state.
void MoonClockView::drawHero(unsigned long now, int hero, int32_t x, int32_t groundY, float lift,
                             float hopProgress, bool facingLeft, bool cheer, bool dizzy) {
  if (sleeping_) {
    x = (hopMinX() + hopMaxX()) / 2;  // asleep: stays put
    lift = 0.0f;
  }
  const bool eating = eatMs_ != 0 && now - eatMs_ < 1500;
  const bool airborne = hopProgress > 0.15f && hopProgress < 0.85f;
  // Now and then it dozes off or thinks for a few seconds while standing around.
  if (now >= heroNextIdleMs_) {
    heroIdleFrame_ = (random(2) == 0) ? 5 : 7;
    heroIdleUntilMs_ = now + 4000 + static_cast<unsigned long>(random(3000));
    heroNextIdleMs_ = heroIdleUntilMs_ + 15000 + static_cast<unsigned long>(random(30000));
  }
  int f = 0;
  if (sleeping_) f = 5;
  else if (sick_) f = 4;
  else if (dizzy) f = 6;
  else if (cheer || eating) f = 2;
  else if (airborne) f = 1;
  else if (mood_ < 20.0f) f = 3;
  else if (now < heroIdleUntilMs_) f = heroIdleFrame_;

  const int32_t top = groundY - kHeroH - static_cast<int32_t>(lroundf(lift));
  charX_ = x;
  charTop_ = top;
  charW_ = kHeroW;
  charH_ = kHeroH;
  int32_t shadowRx = 26 - static_cast<int32_t>(lift * 0.2f);
  if (shadowRx < 8) shadowRx = 8;
  canvas_.fillEllipse(x + kHeroW / 2, groundY + 2, shadowRx, 4, canvas_.color565(40, 42, 52));
  const uint8_t* idx = kHeroIdx[hero][f];
  const uint16_t* pal = kHeroPal[hero][f];
  for (int32_t row = 0; row < kHeroH; ++row) {
    for (int32_t col = 0; col < kHeroW; ++col) {
      const uint8_t ix = idx[row * kHeroW + (facingLeft ? kHeroW - 1 - col : col)];
      if (ix != 0) canvas_.drawPixel(x + col, top + row, pal[ix]);
    }
  }
  if (sleeping_) {
    const int z = static_cast<int>((now / 700) % 4);
    if (z > 0) {
      char zz[4] = {'z', 'z', 'z', 0};
      zz[z] = 0;
      canvas_.setTextDatum(middle_left);
      canvas_.setFont(&fonts::Font4);
      canvas_.setTextColor(canvas_.color565(190, 200, 235));
      canvas_.drawString(zz, x + kHeroW - 6, top + 8);
      canvas_.setTextDatum(top_left);
    }
  }
  if (popupMs_ != 0 && now - popupMs_ < 1400) {
    const float t = static_cast<float>(now - popupMs_) / 1400.0f;
    char text[16];
    snprintf(text, sizeof(text), "+%dkcal", popupKcal_);
    canvas_.setTextDatum(middle_center);
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(canvas_.color565(255, 190, 90));
    canvas_.drawString(text, x + kHeroW / 2, top - 14 - static_cast<int32_t>(t * 22.0f));
    canvas_.setTextDatum(top_left);
  }
  if (cheer) {
    const float t = static_cast<float>(now - cheerStartMs_) / 1800.0f;
    const uint16_t heart = canvas_.color565(255, 105, 150);
    for (int k = 0; k < 3; ++k) {
      const float tk = t * 1.6f - static_cast<float>(k) * 0.22f;
      if (tk < 0.0f || tk > 1.0f) continue;
      const int32_t hx = x + kHeroW / 2 + (k - 1) * 22 + static_cast<int32_t>(sinf(tk * 6.0f + k) * 4.0f);
      const int32_t hy = top - 4 - static_cast<int32_t>(tk * 34.0f);
      drawHeart(hx, hy, heart);
    }
  }
}

// ---- Time editor ------------------------------------------------------------

namespace {

constexpr int kEditYear = 0;
constexpr int kEditMonth = 1;
constexpr int kEditDay = 2;
constexpr int kEditHour = 3;
constexpr int kEditMinute = 4;
constexpr int kTargetMinus = 5;
constexpr int kTargetPlus = 6;
constexpr int kTargetOk = 7;
constexpr int kTargetCancel = 8;

struct HitBox {
  int32_t x, y, w, h;  // top-left and size
};
// Field and button rectangles on the 386x386 layout.
constexpr HitBox kHitBoxes[10] = {
    {86, 82, 80, 36},    // year
    {172, 82, 44, 36},   // month
    {222, 82, 44, 36},   // day
    {104, 136, 84, 70},  // hour
    {198, 136, 84, 70},  // minute
    {36, 226, 100, 48},  // minus
    {250, 226, 100, 48}, // plus
    {148, 226, 90, 48},  // OK
    {66, 296, 120, 34},  // cancel
    {200, 296, 120, 34}, // reset body
};
constexpr int kTargetResetBody = 9;

// Layout box mapped onto the real display.
HitBox scaledBox(int index) {
  const HitBox& b = kHitBoxes[index];
  const float s = layoutScale();
  return {layoutX(static_cast<float>(b.x)), layoutY(static_cast<float>(b.y)),
          static_cast<int32_t>(lroundf(b.w * s)), static_cast<int32_t>(lroundf(b.h * s))};
}

bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
int daysInMonth(int y, int m) {
  static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return (m == 2 && isLeap(y)) ? 29 : d[m - 1];
}
int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

}  // namespace

void MoonClockView::beginTimeEdit(uint32_t unixUtc, bool timeValid, unsigned long now) {
  if (timeValid) {
    const time_t localRaw = static_cast<time_t>(
        static_cast<int64_t>(unixUtc) + static_cast<int64_t>(CLOCK_DISPLAY_UTC_OFFSET_MINUTES) * 60LL);
    tm local = {};
    gmtime_r(&localRaw, &local);
    editValue_[kEditYear] = local.tm_year + 1900;
    editValue_[kEditMonth] = local.tm_mon + 1;
    editValue_[kEditDay] = local.tm_mday;
    editValue_[kEditHour] = local.tm_hour;
    editValue_[kEditMinute] = local.tm_min;
  } else {
    editValue_[kEditYear] = 2026;
    editValue_[kEditMonth] = 1;
    editValue_[kEditDay] = 1;
    editValue_[kEditHour] = 12;
    editValue_[kEditMinute] = 0;
  }
  editField_ = kEditHour;
  editing_ = true;
  editDone_ = false;
  editActivityMs_ = now;
  editPressTarget_ = -1;
  lastFrameMs_ = 0;
  Serial.println("[moon] time editor open");
}

bool MoonClockView::takeTimeEditResult(uint32_t& unixUtc) {
  if (!editDone_) {
    return false;
  }
  editDone_ = false;
  unixUtc = editResult_;
  return true;
}

void MoonClockView::adjustEditField(int field, int delta) {
  int& year = editValue_[kEditYear];
  int& month = editValue_[kEditMonth];
  int& day = editValue_[kEditDay];
  switch (field) {
    case kEditYear:
      year += delta;
      if (year < 2024) year = 2099;
      if (year > 2099) year = 2024;
      break;
    case kEditMonth:
      month += delta;
      if (month < 1) month = 12;
      if (month > 12) month = 1;
      break;
    case kEditDay: {
      const int dim = daysInMonth(year, month);
      day += delta;
      if (day < 1) day = dim;
      if (day > dim) day = 1;
      break;
    }
    case kEditHour:
      editValue_[kEditHour] = (editValue_[kEditHour] + delta + 24) % 24;
      break;
    case kEditMinute:
      editValue_[kEditMinute] = (editValue_[kEditMinute] + delta + 60) % 60;
      break;
    default:
      break;
  }
  const int dim = daysInMonth(year, month);
  if (day > dim) day = dim;
}

int MoonClockView::editHitTest(int32_t x, int32_t y) const {
  for (int i = 0; i < 10; ++i) {
    const HitBox b = scaledBox(i);
    // Generous margin so a fingertip is enough.
    if (x >= b.x - 6 && x < b.x + b.w + 6 && y >= b.y - 6 && y < b.y + b.h + 6) {
      return i;
    }
  }
  return -1;
}

void MoonClockView::timeEditButton(bool increment, unsigned long now) {
  if (!editing_) {
    return;
  }
  editActivityMs_ = now;
  if (increment) {
    adjustEditField(editField_, 1);
  } else {
    editField_ = (editField_ + 1) % 5;
  }
  lastFrameMs_ = 0;
}

void MoonClockView::timeEditTouch(int32_t x, int32_t y, bool wasPressed, bool isPressed,
                                  unsigned long now) {
  if (!editing_) {
    return;
  }
  if (wasPressed) {
    editActivityMs_ = now;
    const int target = editHitTest(x, y);
    editPressTarget_ = target;
    editPressMs_ = now;
    editRepeatMs_ = now;
    if (target >= kEditYear && target <= kEditMinute) {
      editField_ = target;
    } else if (target == kTargetMinus) {
      adjustEditField(editField_, -1);
    } else if (target == kTargetPlus) {
      adjustEditField(editField_, 1);
    } else if (target == kTargetOk) {
      const int64_t days = daysFromCivil(editValue_[kEditYear], editValue_[kEditMonth],
                                         editValue_[kEditDay]);
      const int64_t local = days * 86400LL + editValue_[kEditHour] * 3600LL +
                            editValue_[kEditMinute] * 60LL;
      editResult_ = static_cast<uint32_t>(local - static_cast<int64_t>(CLOCK_DISPLAY_UTC_OFFSET_MINUTES) * 60LL);
      editDone_ = true;
      editing_ = false;
      Serial.println("[moon] time editor saved");
    } else if (target == kTargetResetBody) {
      excessKcal_ = 0.0f;
      bodyDirty_ = true;
      resetFlashMs_ = now;
      Serial.println("[moon] body reset");
    } else if (target == kTargetCancel) {
      editing_ = false;
      Serial.println("[moon] time editor cancelled");
    }
    lastFrameMs_ = 0;
    return;
  }
  // Hold + / - to repeat.
  if (isPressed && (editPressTarget_ == kTargetMinus || editPressTarget_ == kTargetPlus) &&
      now - editPressMs_ > 450) {
    const unsigned long interval = (now - editPressMs_ > 1800) ? 50 : 140;
    if (now - editRepeatMs_ >= interval) {
      editRepeatMs_ = now;
      editActivityMs_ = now;
      adjustEditField(editField_, editPressTarget_ == kTargetPlus ? 1 : -1);
      lastFrameMs_ = 0;
    }
  }
}

void MoonClockView::drawTimeEdit(unsigned long now) {
  canvas_.fillSprite(canvas_.color565(10, 14, 30));
  const uint16_t white = canvas_.color565(240, 244, 250);
  const uint16_t dim = canvas_.color565(130, 140, 165);
  const uint16_t selFill = canvas_.color565(40, 90, 170);
  const uint16_t btnFill = canvas_.color565(34, 44, 74);

  canvas_.setTextDatum(middle_center);
  canvas_.setFont(&fonts::Font4);
  canvas_.setTextColor(canvas_.color565(255, 215, 130));
  canvas_.drawString("SET TIME", M5.Display.width() / 2, layoutY(48));

  char buf[8];
  auto field = [&](int index, const char* text, const lgfx::IFont* font) {
    const HitBox b = scaledBox(index);
    if (index == editField_) {
      canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 8, selFill);
    }
    canvas_.setFont(font);
    canvas_.setTextColor(white);
    canvas_.drawString(text, b.x + b.w / 2, b.y + b.h / 2);
  };
  snprintf(buf, sizeof(buf), "%04d", editValue_[kEditYear]);
  field(kEditYear, buf, &fonts::Font4);
  snprintf(buf, sizeof(buf), "%02d", editValue_[kEditMonth]);
  field(kEditMonth, buf, &fonts::Font4);
  snprintf(buf, sizeof(buf), "%02d", editValue_[kEditDay]);
  field(kEditDay, buf, &fonts::Font4);
  canvas_.setFont(&fonts::Font4);
  canvas_.setTextColor(dim);
  canvas_.drawString("/", layoutX(169), layoutY(100));
  canvas_.drawString("/", layoutX(219), layoutY(100));

  snprintf(buf, sizeof(buf), "%02d", editValue_[kEditHour]);
  field(kEditHour, buf, &fonts::Font7);
  snprintf(buf, sizeof(buf), "%02d", editValue_[kEditMinute]);
  field(kEditMinute, buf, &fonts::Font7);
  canvas_.setFont(&fonts::Font7);
  canvas_.setTextColor(dim);
  canvas_.drawString(":", M5.Display.width() / 2, layoutY(170));

  auto button = [&](int index, const char* label, uint16_t fill) {
    const HitBox b = scaledBox(index);
    canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 10, fill);
    canvas_.setFont(&fonts::Font4);
    canvas_.setTextColor(white);
    canvas_.drawString(label, b.x + b.w / 2, b.y + b.h / 2);
  };
  button(kTargetMinus, "-", btnFill);
  button(kTargetPlus, "+", btnFill);
  button(kTargetOk, "OK", canvas_.color565(40, 140, 90));
  {
    const HitBox b = scaledBox(kTargetCancel);
    canvas_.drawRoundRect(b.x, b.y, b.w, b.h, 10, dim);
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(dim);
    canvas_.drawString("CANCEL", b.x + b.w / 2, b.y + b.h / 2);
    const HitBox r = scaledBox(kTargetResetBody);
    const bool flash = resetFlashMs_ != 0 && now - resetFlashMs_ < 1200;
    canvas_.drawRoundRect(r.x, r.y, r.w, r.h, 10, flash ? canvas_.color565(120, 220, 150) : dim);
    canvas_.setTextColor(flash ? canvas_.color565(120, 220, 150) : dim);
    canvas_.drawString(flash ? "SLIM!" : "RESET BODY", r.x + r.w / 2, r.y + r.h / 2);
  }
  canvas_.setTextDatum(top_left);
}


// ---- Summer water ------------------------------------------------------------
// A body of water in the round screen: the surface stays perpendicular to
// gravity (with a springy lag, so it sloshes) and a 1-D wave field rides on it.

namespace {

constexpr int kWaveN = 56;
float gWaveH[kWaveN];
float gWaveV[kWaveN];

}  // namespace

void MoonClockView::updateWater(unsigned long now) {
  if (!waterInit_) {
    waterInit_ = true;
    lastWaterMs_ = now;
    waterTheta_ = 1.5708f;
    waterOmega_ = 0.0f;
    prevGx_ = 0.0f;
    prevGy_ = 1.0f;
    for (int i = 0; i < kWaveN; ++i) {
      gWaveH[i] = 0.0f;
      gWaveV[i] = 0.0f;
    }
  }
  float dt = static_cast<float>(now - lastWaterMs_) / 1000.0f;
  lastWaterMs_ = now;
  if (dt > 0.08f) dt = 0.08f;
  if (dt <= 0.0f) return;

  // Gravity in screen coordinates (x right, y down). The sensor reports the
  // "up" vector; raw axes are rotated against the screen: right ~ +Y, down ~ +X.
  float gx = 0.0f;
  float gy = 1.0f;
  if (imuValid_) {
    gx = -imuAy_;
    gy = -imuAx_ + 0.18f;  // small downward bias so it settles when flat
  }
  const float target = atan2f(gy, gx);
  float diff = target - waterTheta_;
  while (diff > 3.14159f) diff -= 6.28318f;
  while (diff < -3.14159f) diff += 6.28318f;
  waterOmega_ += (70.0f * diff - 5.0f * waterOmega_) * dt;
  waterTheta_ += waterOmega_ * dt;

  // Shake / acceleration: tilt of the water follows via the spring above, and
  // the lateral change piles water to one side as a wave.
  const float tx = -sinf(waterTheta_);
  const float ty = cosf(waterTheta_);
  const float dgx = gx - prevGx_;
  const float dgy = gy - prevGy_;
  prevGx_ = gx;
  prevGy_ = gy;
  const float lateral = dgx * tx + dgy * ty;
  const float jolt = fabsf(dgx) + fabsf(dgy);
  for (int i = 0; i < kWaveN; ++i) {
    const float u = static_cast<float>(i) / static_cast<float>(kWaveN - 1) * 2.0f - 1.0f;
    gWaveV[i] += 2600.0f * lateral * u;
    if (jolt > 0.25f) {
      gWaveV[i] += (static_cast<float>(nextRandom() % 200) - 100.0f) * jolt * 1.2f;
    }
  }
  const float tms = static_cast<float>(now);
  constexpr int kSub = 4;
  const float sdt = dt / kSub;
  for (int s = 0; s < kSub; ++s) {
    for (int i = 0; i < kWaveN; ++i) {
      const float l = gWaveH[i > 0 ? i - 1 : 0];
      const float r = gWaveH[i < kWaveN - 1 ? i + 1 : kWaveN - 1];
      const float lap = l + r - 2.0f * gWaveH[i];
      const float idle = 6.0f * sinf(tms * 0.0035f + static_cast<float>(i) * 0.33f);
      gWaveV[i] += (320.0f * lap - 9.0f * gWaveH[i] - 2.2f * gWaveV[i] + idle) * sdt;
    }
    for (int i = 0; i < kWaveN; ++i) {
      gWaveH[i] += gWaveV[i] * sdt;
      if (gWaveH[i] > 38.0f) gWaveH[i] = 38.0f;
      if (gWaveH[i] < -38.0f) gWaveH[i] = -38.0f;
    }
  }
}

void MoonClockView::drawWater() {
  const float w = static_cast<float>(M5.Display.width());
  const float h = static_cast<float>(M5.Display.height());
  const float cx = w * 0.5f;
  const float cy = h * 0.5f;
  const float rc = (w < h ? w : h) * 0.5f - 2.0f;
  const float gxv = cosf(waterTheta_);
  const float gyv = sinf(waterTheta_);
  const float txv = -gyv;
  const float tyv = gxv;
  const float level = rc * waterLevelFrac_;  // distance of the surface from the centre along gravity
  const uint16_t deep = canvas_.color565(28, 104, 214);
  const uint16_t mid = canvas_.color565(52, 140, 232);
  const uint16_t light = canvas_.color565(105, 190, 248);
  const uint16_t foam = canvas_.color565(225, 245, 255);

  struct P { float x, y; };
  P surf[kWaveN];
  P band[kWaveN];
  P far_[kWaveN];
  bool ok[kWaveN];
  for (int i = 0; i < kWaveN; ++i) {
    const float u = (static_cast<float>(i) / static_cast<float>(kWaveN - 1) * 2.0f - 1.0f) * rc;
    const float half = sqrtf(fmaxf(rc * rc - u * u, 0.0f));
    float s = level - gWaveH[i];
    if (s > half) s = half;
    if (s < -half) s = -half;
    float sb = s + 16.0f;
    if (sb > half) sb = half;
    surf[i] = {cx + u * txv + s * gxv, cy + u * tyv + s * gyv};
    band[i] = {cx + u * txv + sb * gxv, cy + u * tyv + sb * gyv};
    far_[i] = {cx + u * txv + half * gxv, cy + u * tyv + half * gyv};
    ok[i] = true;
  }
  auto tri = [&](const P& a, const P& b, const P& c, uint16_t col) {
    canvas_.fillTriangle(static_cast<int32_t>(a.x), static_cast<int32_t>(a.y), static_cast<int32_t>(b.x),
                         static_cast<int32_t>(b.y), static_cast<int32_t>(c.x), static_cast<int32_t>(c.y), col);
  };
  for (int i = 0; i + 1 < kWaveN; ++i) {
    tri(surf[i], surf[i + 1], far_[i + 1], deep);
    tri(surf[i], far_[i + 1], far_[i], deep);
  }
  // Mid-tone layer: closer to the surface than the deep body.
  for (int i = 0; i + 1 < kWaveN; ++i) {
    P m0 = {surf[i].x * 0.0f + (surf[i].x + far_[i].x) * 0.5f, (surf[i].y + far_[i].y) * 0.5f};
    P m1 = {(surf[i + 1].x + far_[i + 1].x) * 0.5f, (surf[i + 1].y + far_[i + 1].y) * 0.5f};
    tri(surf[i], surf[i + 1], m1, mid);
    tri(surf[i], m1, m0, mid);
  }
  for (int i = 0; i + 1 < kWaveN; ++i) {
    tri(surf[i], surf[i + 1], band[i + 1], light);
    tri(surf[i], band[i + 1], band[i], light);
  }
  for (int i = 0; i + 1 < kWaveN; ++i) {
    canvas_.drawLine(static_cast<int32_t>(surf[i].x), static_cast<int32_t>(surf[i].y),
                     static_cast<int32_t>(surf[i + 1].x), static_cast<int32_t>(surf[i + 1].y), foam);
    canvas_.drawLine(static_cast<int32_t>(surf[i].x) + static_cast<int32_t>(gxv * 1.5f),
                     static_cast<int32_t>(surf[i].y) + static_cast<int32_t>(gyv * 1.5f),
                     static_cast<int32_t>(surf[i + 1].x) + static_cast<int32_t>(gxv * 1.5f),
                     static_cast<int32_t>(surf[i + 1].y) + static_cast<int32_t>(gyv * 1.5f), foam);
  }
  // A few bubbles rising toward the surface.
  const float tm = static_cast<float>(lastWaterMs_);
  for (int k = 0; k < 7; ++k) {
    const float u = (static_cast<float>((k * 97) % 300) / 300.0f * 2.0f - 1.0f) * rc * 0.7f;
    const float half = sqrtf(fmaxf(rc * rc - u * u, 0.0f));
    const float depth = fmodf(tm * 0.02f + static_cast<float>(k) * 47.0f, 100.0f) / 100.0f;
    const float s = half - (half - level - 14.0f) * depth;
    if (s < level + 12.0f || s > half - 6.0f) continue;
    canvas_.drawCircle(static_cast<int32_t>(cx + u * txv + s * gxv),
                       static_cast<int32_t>(cy + u * tyv + s * gyv), 2 + (k % 2), foam);
  }
}

// ---- Solar-term decoration ---------------------------------------------------

void MoonClockView::drawSnowPile(int percent, unsigned long now) {
  (void)now;
  if (percent <= 0) {
    return;
  }
  const int32_t w = M5.Display.width();
  const int32_t h = M5.Display.height();
  const float cxf = static_cast<float>(w) * 0.5f;
  const float cyf = static_cast<float>(h) * 0.5f;
  const float rad = static_cast<float>(w < h ? w : h) * 0.5f;
  const int32_t baseTop = h - h * percent / 100;
  const uint16_t white = canvas_.color565(250, 252, 255);
  const uint16_t body = canvas_.color565(222, 233, 250);
  const uint16_t shade = canvas_.color565(190, 207, 235);
  for (int32_t x = 0; x < w; ++x) {
    const float dx = static_cast<float>(x) - cxf;
    const float inside = rad * rad - dx * dx;
    if (inside <= 0.0f) {
      continue;
    }
    const int32_t bottom = static_cast<int32_t>(cyf + sqrtf(inside));
    // Soft drifts: a couple of overlapping sine waves.
    const int32_t top = baseTop - static_cast<int32_t>(3.5f * sinf(static_cast<float>(x) * 0.045f) +
                                                        2.0f * sinf(static_cast<float>(x) * 0.13f + 1.0f));
    if (top >= bottom) {
      continue;
    }
    canvas_.drawFastVLine(x, top, bottom - top + 1, body);
    canvas_.drawFastVLine(x, top, 3, white);
    if (bottom - top > 14) {
      canvas_.drawFastVLine(x, bottom - 6, 6, shade);
    }
  }
}

void MoonClockView::drawExtras(bool night, unsigned long now) {
  const float t = static_cast<float>(now);
  if (extras_ & kExGlare && !night) {
    const uint16_t sun = canvas_.color565(255, 238, 140);
    const uint16_t ray = canvas_.color565(255, 214, 90);
    const int32_t sx = layoutX(72);
    const int32_t sy = layoutY(84);
    for (int k = 0; k < 12; ++k) {
      const float a = static_cast<float>(k) * 0.5236f + t * 0.0004f;
      canvas_.drawLine(sx + static_cast<int32_t>(cosf(a) * 26.0f), sy + static_cast<int32_t>(sinf(a) * 26.0f),
                       sx + static_cast<int32_t>(cosf(a) * 36.0f), sy + static_cast<int32_t>(sinf(a) * 36.0f), ray);
    }
    canvas_.fillCircle(sx, sy, 21, sun);
  }
  if (extras_ & kExHydrangea) {
    // Hydrangea bouquets in the bottom corners: three round heads (violet, pink,
    // blue) dotted with four-petal florets, on green leaves.
    const int32_t spots[2][2] = {{66, 314}, {322, 314}};
    for (int s = 0; s < 2; ++s) {
      const int32_t bx = layoutX(static_cast<float>(spots[s][0]));
      const int32_t by = layoutY(static_cast<float>(spots[s][1]));
      const uint16_t leaf = canvas_.color565(86, 160, 70);
      const uint16_t leafDark = canvas_.color565(52, 120, 55);
      // Leaves behind the heads.
      canvas_.fillTriangle(bx - 30, by - 6, bx - 8, by - 30, bx - 4, by - 6, leaf);
      canvas_.fillTriangle(bx + 30, by - 4, bx + 10, by - 30, bx + 4, by - 6, leaf);
      canvas_.fillTriangle(bx - 28, by + 20, bx - 6, by + 10, bx - 2, by + 32, leaf);
      canvas_.fillTriangle(bx + 28, by + 20, bx + 6, by + 10, bx + 2, by + 32, leaf);
      canvas_.drawLine(bx - 30, by - 6, bx - 6, by - 6, leafDark);
      canvas_.drawLine(bx + 30, by + 20, bx + 4, by + 16, leafDark);
      struct Head {
        int32_t dx, dy, rx, ry;
        uint16_t base, light;
      };
      const uint16_t violet = canvas_.color565(150, 128, 222);
      const uint16_t violetL = canvas_.color565(190, 165, 240);
      const uint16_t pink = canvas_.color565(226, 150, 214);
      const uint16_t pinkL = canvas_.color565(247, 190, 235);
      const uint16_t blue = canvas_.color565(112, 150, 232);
      const uint16_t blueL = canvas_.color565(160, 195, 248);
      const Head heads[3] = {
          {-17, -4, 23, 18, s == 0 ? violet : pink, s == 0 ? violetL : pinkL},
          {15, -9, 22, 17, s == 0 ? pink : violet, s == 0 ? pinkL : violetL},
          {-1, 10, 26, 19, blue, blueL},
      };
      const uint16_t floret = canvas_.color565(250, 240, 255);
      const uint16_t floretMid = canvas_.color565(255, 220, 120);
      for (int hI = 0; hI < 3; ++hI) {
        const Head& hd = heads[hI];
        canvas_.fillEllipse(bx + hd.dx, by + hd.dy, hd.rx, hd.ry, hd.base);
        // Watercolour-like lighter patch at the upper left of each head.
        canvas_.fillEllipse(bx + hd.dx - hd.rx / 4, by + hd.dy - hd.ry / 3, hd.rx * 2 / 3, hd.ry / 2, hd.light);
        // Four-petal florets.
        for (int k = 0; k < 5; ++k) {
          const int32_t fx = bx + hd.dx + ((k * 11 + hI * 5) % (hd.rx + 1)) - hd.rx / 2;
          const int32_t fy = by + hd.dy + ((k * 7 + hI * 3) % (hd.ry + 1)) - hd.ry / 2;
          canvas_.fillCircle(fx - 2, fy, 2, floret);
          canvas_.fillCircle(fx + 2, fy, 2, floret);
          canvas_.fillCircle(fx, fy - 2, 2, floret);
          canvas_.fillCircle(fx, fy + 2, 2, floret);
          canvas_.drawPixel(fx, fy, floretMid);
        }
      }
    }
  }
  if ((extras_ & kExDragonfly) && !night) {
    const float span = static_cast<float>(M5.Display.width()) + 80.0f;
    const float px = fmodf(t * 0.045f, span) - 40.0f;
    const float py = static_cast<float>(layoutY(100.0f)) + 28.0f * sinf(t * 0.003f);
    const int32_t x = static_cast<int32_t>(px);
    const int32_t y = static_cast<int32_t>(py);
    const uint16_t red = canvas_.color565(220, 50, 40);
    const uint16_t wing = canvas_.color565(235, 240, 250);
    canvas_.drawLine(x - 7, y, x + 7, y, red);
    canvas_.drawLine(x - 7, y + 1, x + 7, y + 1, red);
    canvas_.fillCircle(x + 8, y, 2, red);
    const int32_t flap = ((now / 80) % 2) ? 4 : 2;
    canvas_.drawLine(x, y, x - 3, y - flap - 3, wing);
    canvas_.drawLine(x, y, x + 3, y - flap - 3, wing);
    canvas_.drawLine(x, y, x - 3, y + flap + 3, wing);
    canvas_.drawLine(x, y, x + 3, y + flap + 3, wing);
  }
  if ((extras_ & kExFirefly) && night) {
    for (int i = 0; i < 9; ++i) {
      const float fx = static_cast<float>(layoutX(70.0f + static_cast<float>((i * 53) % 250))) + 14.0f * sinf(t * 0.0007f + i * 2.1f);
      const float fy = static_cast<float>(layoutY(90.0f + static_cast<float>((i * 71) % 200))) + 10.0f * sinf(t * 0.0009f + i * 1.3f);
      const float glow = 0.5f + 0.5f * sinf(t * 0.003f + static_cast<float>(i) * 1.9f);
      const int32_t x = static_cast<int32_t>(fx);
      const int32_t y = static_cast<int32_t>(fy);
      if (glow > 0.25f) {
        canvas_.fillCircle(x, y, 3, canvas_.color565(40, static_cast<uint8_t>(70 * glow), 20));
        canvas_.fillCircle(x, y, 1, canvas_.color565(220, 255, static_cast<uint8_t>(110 * glow + 40)));
      }
    }
  }
}

void MoonClockView::drawOutfit(unsigned long now, int32_t left, int32_t top, float sw, float sh,
                               bool facingLeft, bool eyesFree) {
  if (outfit_ == 0) {
    return;
  }
  M5Canvas& c = canvas_;
  // Head top centre (source col 33, row 2), mirrored when facing left.
  const int32_t hx = left + static_cast<int32_t>((facingLeft ? 30 : 33) * sw);
  const int32_t hy = top + static_cast<int32_t>(2 * sh);
  const int32_t halfHead = static_cast<int32_t>(24 * sw);

  auto flower = [&](int32_t x, int32_t y, uint16_t petal) {
    for (int k = 0; k < 5; ++k) {
      const float a = static_cast<float>(k) * 1.2566f;
      c.fillCircle(x + static_cast<int32_t>(cosf(a) * 4.0f), y + static_cast<int32_t>(sinf(a) * 4.0f), 3, petal);
    }
    c.fillCircle(x, y, 2, c.color565(255, 215, 80));
  };

  if (outfit_ & kOutScarf) {
    const uint16_t red = c.color565(205, 45, 55);
    const uint16_t dark = c.color565(150, 25, 35);
    const int32_t sx = left + static_cast<int32_t>(10 * sw);
    c.fillRect(sx, top + static_cast<int32_t>(19 * sh), static_cast<int32_t>(47 * sw),
               static_cast<int32_t>(4 * sh) + 1, red);
    c.fillRect(sx + static_cast<int32_t>((facingLeft ? 3 : 38) * sw), top + static_cast<int32_t>(21 * sh),
               static_cast<int32_t>(6 * sw), static_cast<int32_t>(11 * sh), dark);
  }
  if (outfit_ & kOutBeanie) {
    const uint16_t knit = c.color565(60, 110, 200);
    c.fillArc(hx, hy + 4, 0, halfHead - 2, 180, 360, knit);
    c.fillRect(hx - halfHead + 2, hy + 1, (halfHead - 2) * 2, 5, c.color565(235, 240, 250));
    c.fillCircle(hx, hy - halfHead + 2, 5, c.color565(250, 250, 255));
  }
  if (outfit_ & kOutSnowCap) {
    c.fillEllipse(hx, hy - ((outfit_ & kOutBeanie) ? halfHead - 3 : 0) + 1, 14, 3, c.color565(250, 252, 255));
  }
  if (outfit_ & kOutStraw) {
    c.fillEllipse(hx, hy + 2, halfHead + 8, 5, c.color565(238, 205, 120));
    c.fillRoundRect(hx - halfHead / 2 - 2, hy - 13, halfHead + 4, 15, 4, c.color565(245, 215, 130));
    c.fillRect(hx - halfHead / 2 - 2, hy - 3, halfHead + 4, 3, c.color565(200, 60, 60));
  }
  if (outfit_ & kOutUmbrella) {
    // Open umbrella: wide flat canopy of alternating panels, scalloped edge,
    // finial on top and a pole down to the head.
    const int32_t ucy = hy - 17;
    constexpr int kPanels = 8;
    const float rxU = 42.0f;
    const float ryU = 24.0f;
    const uint16_t panelA = c.color565(60, 120, 225);
    const uint16_t panelB = c.color565(245, 248, 255);
    // Gores run from the apex at the top down to the scalloped edge: meridian k
    // is x = x_k * sqrt(1 - t^2) at height t * ryU above the base.
    constexpr int kSteps = 6;
    auto meridianX = [&](int k, float t) {
      const float xk = -rxU * cosf(3.14159f * static_cast<float>(k) / static_cast<float>(kPanels));
      return static_cast<int32_t>(hx + xk * sqrtf(fmaxf(1.0f - t * t, 0.0f)));
    };
    for (int k = 0; k < kPanels; ++k) {
      const uint16_t col = (k % 2) ? panelA : panelB;
      for (int i = 0; i < kSteps; ++i) {
        const float t0 = static_cast<float>(i) / kSteps;
        const float t1 = static_cast<float>(i + 1) / kSteps;
        const int32_t y0 = ucy - static_cast<int32_t>(ryU * t0);
        const int32_t y1 = ucy - static_cast<int32_t>(ryU * t1);
        const int32_t xa0 = meridianX(k, t0);
        const int32_t xb0 = meridianX(k + 1, t0);
        const int32_t xa1 = meridianX(k, t1);
        const int32_t xb1 = meridianX(k + 1, t1);
        c.fillTriangle(xa0, y0, xb0, y0, xa1, y1, col);
        c.fillTriangle(xb0, y0, xb1, y1, xa1, y1, col);
      }
      // Scallop hanging below the base between two ribs.
      const int32_t xl = meridianX(k, 0.0f);
      const int32_t xr = meridianX(k + 1, 0.0f);
      c.fillArc((xl + xr) / 2, ucy, 0, (xr - xl) / 2 + 1, 0, 180, col);
    }
    c.drawLine(hx - static_cast<int32_t>(rxU), ucy, hx + static_cast<int32_t>(rxU), ucy,
               c.color565(30, 60, 130));
    c.fillRect(hx - 1, ucy - static_cast<int32_t>(ryU) - 5, 3, 6, c.color565(70, 70, 80));
    c.fillRect(hx - 1, ucy, 3, hy + 10 - ucy, c.color565(70, 70, 80));
  }
  if (outfit_ & kOutFlower) {
    flower(hx + halfHead - 6, hy - 1, c.color565(255, 150, 190));
  }
  if (outfit_ & kOutCrown) {
    flower(hx - halfHead + 8, hy - 1, c.color565(255, 170, 200));
    flower(hx, hy - 3, c.color565(255, 235, 245));
    flower(hx + halfHead - 8, hy - 1, c.color565(255, 150, 190));
  }
  if (outfit_ & kOutLeaf) {
    c.fillTriangle(hx - 6, hy, hx + 6, hy, hx, hy - 10, c.color565(70, 170, 70));
    c.drawLine(hx, hy, hx, hy - 10, c.color565(40, 120, 50));
  }
  if (outfit_ & kOutRedLeaf) {
    c.fillTriangle(hx - 6, hy, hx + 6, hy, hx, hy - 10, c.color565(215, 60, 35));
    c.fillTriangle(hx - 3, hy, hx + 9, hy - 2, hx + 3, hy - 9, c.color565(245, 190, 50));
  }
  if (outfit_ & kOutYuzu) {
    c.fillCircle(hx, hy - ((outfit_ & kOutBeanie) ? halfHead + 4 : 6), 7, c.color565(250, 210, 40));
    c.drawPixel(hx - 2, hy - ((outfit_ & kOutBeanie) ? halfHead + 6 : 8), c.color565(255, 245, 160));
  }
  if (outfit_ & kOutLadybug) {
    const int32_t bx = hx + 8;
    const int32_t by = hy - 3;
    c.fillCircle(bx, by, 5, c.color565(220, 40, 40));
    c.drawLine(bx, by - 5, bx, by + 5, c.color565(30, 30, 30));
    c.fillCircle(bx - 2, by - 1, 1, c.color565(30, 30, 30));
    c.fillCircle(bx + 2, by + 1, 1, c.color565(30, 30, 30));
    c.fillCircle(bx, by - 5, 2, c.color565(30, 30, 30));
  }
  if ((outfit_ & kOutSunglasses) && eyesFree) {
    const uint16_t lens = c.color565(15, 15, 25);
    const int32_t y0 = top + static_cast<int32_t>(10 * sh);
    const int32_t y1 = top + static_cast<int32_t>(18 * sh);
    const int32_t lx0 = left + static_cast<int32_t>((facingLeft ? 44 : 12) * sw);
    const int32_t lx1 = left + static_cast<int32_t>((facingLeft ? 53 : 21) * sw);
    const int32_t rx0 = left + static_cast<int32_t>((facingLeft ? 12 : 44) * sw);
    const int32_t rx1 = left + static_cast<int32_t>((facingLeft ? 21 : 53) * sw);
    c.fillRoundRect(lx0, y0, lx1 - lx0, y1 - y0, 2, lens);
    c.fillRoundRect(rx0, y0, rx1 - rx0, y1 - y0, 2, lens);
    c.drawLine(lx1, y0 + 2, rx0, y0 + 2, lens);
    c.drawPixel(lx0 + 2, y0 + 2, c.color565(200, 220, 255));
    c.drawPixel(rx0 + 2, y0 + 2, c.color565(200, 220, 255));
  }
  if (outfit_ & kOutSweat) {
    const float f = fmodf(static_cast<float>(now) * 0.0012f, 1.0f);
    const int32_t sx = hx + halfHead + 4;
    const int32_t sy = hy + 8 + static_cast<int32_t>(f * 18.0f);
    c.fillCircle(sx, sy + 2, 2, c.color565(120, 190, 255));
    c.fillTriangle(sx - 2, sy + 1, sx + 2, sy + 1, sx, sy - 4, c.color565(120, 190, 255));
  }
}


// ---- Pages: Pomodoro and schedule -------------------------------------------

namespace {
constexpr int kPomoStart = 10;  // hit-box ids (screen layout 386x386)
constexpr int kPomoReset = 11;
constexpr int kPomoSkip = 12;
const HitBox kPomoBoxes[8] = {{123, 215, 140, 42}, {98, 268, 86, 30}, {202, 268, 86, 30},
                              {96, 118, 194, 64},   // time (tap to edit)
                              {70, 268, 54, 30}, {130, 268, 54, 30}, {190, 268, 54, 30}, {250, 268, 54, 30}};

HitBox scaledPomoBox(int i) {
  const HitBox& b = kPomoBoxes[i];
  const float s = layoutScale();
  return {layoutX(static_cast<float>(b.x)), layoutY(static_cast<float>(b.y)),
          static_cast<int32_t>(lroundf(b.w * s)), static_cast<int32_t>(lroundf(b.h * s))};
}
}  // namespace

void MoonClockView::swipe(int dir, unsigned long now) {
  (void)now;
  int p = static_cast<int>(page_);
  p = (p + (dir > 0 ? 1 : 6)) % 7;  // endless
  if (static_cast<Page>(p) != page_) {
    page_ = static_cast<Page>(p);
    alarmEditDay_ = -1;
    if (page_ != Page::Games) {
      gameMode_ = 0;
      gJPhase_ = 0;
      gPhase_ = 0;
    }
    lastFrameMs_ = 0;
    Serial.printf("[moon] page=%d\n", p);
  }
}

unsigned long MoonClockView::pomoRemaining(unsigned long now) const {
  if (!pomoRunning_) {
    return pomoRemainMs_;
  }
  return pomoEndMs_ > now ? pomoEndMs_ - now : 0;
}

void MoonClockView::pomoComplete(unsigned long now) {
  pomoAlert_ = true;
  pomoFlashMs_ = now;
  if (pomoPhase_ == 0) {
    ++pomoDone_;
    pomoPhase_ = (pomoDone_ % 4 == 0) ? 2 : 1;
    pomoRemainMs_ = pomoDurationMs(pomoPhase_);
    pomoRunning_ = true;  // breaks start by themselves
    pomoEndMs_ = now + pomoRemainMs_;
  } else {
    pomoPhase_ = 0;
    pomoRemainMs_ = pomoDurationMs(0);
    pomoRunning_ = false;  // wait for the next focus to be started
  }
  cheerStartMs_ = now;
  cheerUntilMs_ = now + 2500;
  Serial.printf("[pomodoro] phase=%d done=%d\n", pomoPhase_, pomoDone_);
}

void MoonClockView::backgroundTick(unsigned long now) {
  if (pomoRunning_ && now >= pomoEndMs_) {
    pomoComplete(now);
  }
}

void MoonClockView::pageTap(int32_t x, int32_t y, unsigned long now) {
  switch (page_) {
    case Page::Pomodoro: pomodoroTap(x, y, now); break;
    case Page::Alarm: alarmTap(x, y, now); break;
    case Page::Steps: stepsTap(x, y, now); break;
    case Page::Games: gamesTap(x, y, now); break;
    case Page::Dex: dexTap(x, y, now); break;
    case Page::Settings: settingsTap(x, y, now); break;
    default: break;
  }
}

void MoonClockView::pomodoroTap(int32_t x, int32_t y, unsigned long now) {
  auto hit = [&](int i) {
    const HitBox b = scaledPomoBox(i);
    return x >= b.x - 4 && x < b.x + b.w + 4 && y >= b.y - 4 && y < b.y + b.h + 4;
  };
  if (pomoEditing_) {
    static const int kStep[4] = {-5, -1, 1, 5};
    for (int k = 0; k < 4; ++k) {
      if (hit(4 + k)) {
        int v = static_cast<int>(pomoMin_[pomoPhase_]) + kStep[k];
        if (v < 1) v = 1;
        if (v > 99) v = 99;
        pomoMin_[pomoPhase_] = static_cast<uint8_t>(v);
        pomoRemainMs_ = pomoDurationMs(pomoPhase_);
        pomoDirty_ = true;
      }
    }
    if (hit(0) || hit(3)) {
      pomoEditing_ = false;  // OK
    }
    lastFrameMs_ = 0;
    return;
  }
  if (hit(3)) {
    // Tap the time: pause and edit this phase's length.
    if (pomoRunning_) {
      pomoRemainMs_ = pomoRemaining(now);
      pomoRunning_ = false;
    }
    pomoEditing_ = true;
    pomoRemainMs_ = pomoDurationMs(pomoPhase_);
  } else if (hit(0)) {
    if (pomoRunning_) {
      pomoRemainMs_ = pomoRemaining(now);
      pomoRunning_ = false;
    } else {
      pomoRunning_ = true;
      pomoEndMs_ = now + pomoRemainMs_;
    }
  } else if (hit(1)) {
    pomoPhase_ = 0;
    pomoRunning_ = false;
    pomoRemainMs_ = pomoDurationMs(0);
    pomoDone_ = 0;
  } else if (hit(2)) {
    pomoPhase_ = (pomoPhase_ == 0) ? 1 : 0;
    pomoRunning_ = false;
    pomoRemainMs_ = pomoDurationMs(pomoPhase_);
  }
  lastFrameMs_ = 0;
}

void MoonClockView::blitClawd(int32_t left, int32_t top, bool mirror) {
  for (int32_t row = 0; row < kClawdHeight; ++row) {
    for (int32_t col = 0; col < kClawdWidth; ++col) {
      const uint16_t pixel = kClawdPixels[row * kClawdWidth + col];
      if (pixel == 0xFFFF) continue;
      canvas_.drawPixel(left + (mirror ? kClawdWidth - 1 - col : col), top + row, pixel);
    }
  }
}

void MoonClockView::drawPomodoroPage(unsigned long now) {
  const bool focus = pomoPhase_ == 0;
  const uint16_t bg = focus ? canvas_.color565(34, 12, 16) : canvas_.color565(10, 30, 24);
  const uint16_t accent = focus ? canvas_.color565(240, 80, 66) : canvas_.color565(80, 205, 140);
  const uint16_t track = focus ? canvas_.color565(70, 30, 34) : canvas_.color565(24, 64, 50);
  const uint16_t white = canvas_.color565(240, 244, 248);
  canvas_.fillSprite(bg);

  const int32_t W = M5.Display.width();
  const int32_t H = M5.Display.height();
  const int32_t cx = W / 2;
  const int32_t cy = H / 2;
  const int32_t rOut = (W < H ? W : H) / 2 - 6;
  const int32_t rIn = rOut - 12;

  const unsigned long total = pomoDurationMs(pomoPhase_);
  const unsigned long remain = pomoRemaining(now);
  float frac = total > 0 ? static_cast<float>(total - (remain > total ? total : remain)) /
                               static_cast<float>(total)
                         : 0.0f;
  canvas_.fillArc(cx, cy, rIn, rOut, 0, 360, track);
  if (frac > 0.002f) {
    const float a0 = 270.0f;
    const float a1 = 270.0f + 360.0f * frac;
    if (a1 <= 360.0f) {
      canvas_.fillArc(cx, cy, rIn, rOut, a0, a1, accent);
    } else {
      canvas_.fillArc(cx, cy, rIn, rOut, a0, 360.0f, accent);
      canvas_.fillArc(cx, cy, rIn, rOut, 0.0f, a1 - 360.0f, accent);
    }
  }

  // Clawd: sits and works while focusing, hops while on a break.
  const unsigned long sec = remain / 1000UL;
  int32_t bob = 0;
  if (!focus && pomoRunning_) {
    const float p = fmodf(static_cast<float>(now) / 700.0f, 1.0f);
    bob = -static_cast<int32_t>(4.0f * 12.0f * p * (1.0f - p));
  } else if (pomoRunning_) {
    bob = ((now / 500) % 2) ? -1 : 0;
  }
  const bool flash = pomoFlashMs_ != 0 && now - pomoFlashMs_ < 2500;
  blitClawd(cx - kClawdWidth / 2, layoutY(30) + bob + (flash ? -((now / 120) % 2) * 6 : 0), false);

  canvas_.setTextDatum(middle_center);
  canvas_.setFont(&fonts::Font4);
  canvas_.setTextColor(accent);
  const char* label = focus ? "FOCUS" : (pomoPhase_ == 1 ? "BREAK" : "LONG BREAK");
  canvas_.drawString(label, cx, layoutY(98));

  char text[8];
  snprintf(text, sizeof(text), "%02lu:%02lu", sec / 60UL, sec % 60UL);
  canvas_.setFont(&fonts::Font7);
  canvas_.setTextColor(white);
  canvas_.drawString(text, cx, layoutY(150));

  // Tomato dots: pomodoros completed in the current set of four.
  const int filled = (pomoPhase_ == 2) ? 4 : (pomoDone_ % 4);
  for (int i = 0; i < 4; ++i) {
    const int32_t dx = cx + (i - 2) * layoutScale() * 22 + static_cast<int32_t>(11 * layoutScale());
    if (i < filled) {
      canvas_.fillCircle(dx, layoutY(196), 7, canvas_.color565(240, 80, 66));
      canvas_.fillRect(dx - 2, layoutY(196) - 9, 4, 3, canvas_.color565(80, 190, 90));
    } else {
      canvas_.drawCircle(dx, layoutY(196), 7, canvas_.color565(120, 70, 74));
    }
  }

  auto button = [&](int i, const char* labelText, uint16_t fill, uint16_t textCol, const lgfx::IFont* font) {
    const HitBox b = scaledPomoBox(i);
    canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 10, fill);
    canvas_.setFont(font);
    canvas_.setTextColor(textCol);
    canvas_.drawString(labelText, b.x + b.w / 2, b.y + b.h / 2);
  };
  if (pomoEditing_) {
    // Edit mode: underline the time and show +/- steps.
    const HitBox t = scaledPomoBox(3);
    canvas_.fillRoundRect(t.x + t.w / 6, t.y + t.h - 4, t.w * 2 / 3, 3, 1, accent);
    button(0, "OK", accent, canvas_.color565(20, 20, 24), &fonts::Font4);
    static const char* const kLabels[4] = {"-5", "-1", "+1", "+5"};
    for (int k = 0; k < 4; ++k) {
      button(4 + k, kLabels[k], track, white, &fonts::Font4);
    }
  } else {
    button(0, pomoRunning_ ? "PAUSE" : "START", accent, canvas_.color565(20, 20, 24), &fonts::Font4);
    button(1, "RESET", track, white, &fonts::Font2);
    button(2, "SKIP", track, white, &fonts::Font2);
  }
  canvas_.setTextDatum(top_left);
  drawPageDots(layoutY(334));
}


// ---- Stopwatch and settings pages ---------------------------------------------

namespace {
const HitBox kAlRowBox = {64, 62, 258, 33};   // row i: y + 33 * i
const HitBox kAlEditBoxes[8] = {{98, 150, 86, 34}, {202, 150, 86, 34},
                                {98, 194, 44, 34}, {146, 194, 44, 34}, {194, 194, 44, 34}, {242, 194, 44, 34},
                                {123, 244, 140, 40}, {0, 0, 0, 0}};
const HitBox kSetBoxes[4] = {{98, 80, 190, 34}, {98, 118, 190, 34}, {98, 156, 190, 34}, {98, 194, 190, 34}};
const HitBox kCareTestBox = {98, 232, 60, 34};
const HitBox kPetTestBox = {163, 232, 60, 34};
const HitBox kEventTestBox = {228, 232, 60, 34};

HitBox scaledRect(const HitBox& b) {
  const float s = layoutScale();
  return {layoutX(static_cast<float>(b.x)), layoutY(static_cast<float>(b.y)),
          static_cast<int32_t>(lroundf(b.w * s)), static_cast<int32_t>(lroundf(b.h * s))};
}
bool hitRect(const HitBox& b, int32_t x, int32_t y) {
  const HitBox r = scaledRect(b);
  return x >= r.x - 4 && x < r.x + r.w + 4 && y >= r.y - 4 && y < r.y + r.h + 4;
}
}  // namespace

void MoonClockView::drawPageDots(int32_t y) {
  const int32_t cx = M5.Display.width() / 2;
  const int32_t gap = static_cast<int32_t>(16 * layoutScale());
  for (int i = 0; i < 7; ++i) {
    const int32_t x = cx + i * gap - (6 * gap) / 2;
    if (i == static_cast<int>(page_)) {
      canvas_.fillCircle(x, y, 4, canvas_.color565(240, 244, 250));
    } else {
      canvas_.fillCircle(x, y, 3, canvas_.color565(90, 98, 120));
    }
  }
}


// ---- Mini games --------------------------------------------------------------------
namespace {
const HitBox kGameBtnA = {83, 126, 220, 50};
const HitBox kGameBtnB = {83, 196, 220, 50};
const HitBox kGameBack = {52, 56, 84, 30};  // top left, away from the pad
const HitBox kHandBox[3] = {{46, 262, 86, 50}, {150, 262, 86, 50}, {254, 262, 86, 50}};
const HitBox kDirBox[4] = {{150, 206, 86, 46}, {150, 310, 86, 46}, {60, 258, 86, 46}, {240, 258, 86, 46}};  // up down left right
const char* const kHandName[3] = {"グー", "チョキ", "パー"};
const char* const kDirName[4] = {"うえ", "した", "ひだり", "みぎ"};
// Apex 50 px, about 0.81 s in the air (1.25x the original width).
constexpr float kJumpV0 = 247.0f;    // px/s
constexpr float kJumpV1 = 235.0f;    // second jump in the air
constexpr float kJumpGravity = 610.0f;
}  // namespace

void MoonClockView::awardGameMood(float points) {
  const unsigned long now = millis();
  if (gameBudgetMs_ == 0) gameBudgetMs_ = now;
  gameBudget_ += static_cast<float>(now - gameBudgetMs_) / 300000.0f;  // +1 per 5 min
  gameBudgetMs_ = now;
  if (gameBudget_ > 6.0f) gameBudget_ = 6.0f;
  const float take = points < gameBudget_ ? points : gameBudget_;
  if (take <= 0.0f) return;
  gameBudget_ -= take;
  mood_ = mood_ + take > 100.0f ? 100.0f : mood_ + take;
  careDirty_ = true;
}

void MoonClockView::gamesTap(int32_t x, int32_t y, unsigned long now) {
  if (gameMode_ == 0) {
    if (hitRect(kGameBtnA, x, y)) {
      gameMode_ = 1;
      gPhase_ = 0;
      gMsg_ = "じゃんけん…";
    } else if (hitRect(kGameBtnB, x, y)) {
      gameMode_ = 2;
      gJPhase_ = 0;
      gJScore_ = 0;
    }
    return;
  }
  if (hitRect(kGameBack, x, y) && !(gameMode_ == 2 && gJPhase_ == 1)) {
    gameMode_ = 0;
    return;
  }
  if (gameMode_ == 1) {
    if (gPhase_ == 0) {
      for (int i = 0; i < 3; ++i) {
        if (hitRect(kHandBox[i], x, y)) {
          gUserHand_ = static_cast<int8_t>(i);
          // The pet is kind: you win half of the time, draw a quarter, lose a quarter.
          const long r = random(100);
          gJankenRes_ = r < 50 ? 1 : (r < 75 ? 0 : -1);
          // rock(0) beats scissors(1) beats paper(2) beats rock
          gPetHand_ = static_cast<int8_t>(gJankenRes_ > 0 ? (gUserHand_ + 1) % 3
                                                         : (gJankenRes_ == 0 ? gUserHand_ : (gUserHand_ + 2) % 3));
          gPhase_ = 1;
          gStateMs_ = now;
          return;
        }
      }
    } else if (gPhase_ == 2) {
      for (int i = 0; i < 4; ++i) {
        if (hitRect(kDirBox[i], x, y)) {
          gUserDir_ = static_cast<int8_t>(i);
          // You point: the pet looks your way 40% of the time. The pet points: it matches your look only 20%.
          const bool same = random(100) < (gJankenRes_ > 0 ? 40 : 20);
          gPetDir_ = same ? gUserDir_ : static_cast<int8_t>((gUserDir_ + 1 + random(3)) % 4);
          gPhase_ = 3;
          gStateMs_ = now;
          return;
        }
      }
    }
  } else if (gameMode_ == 2) {
    if (gJPhase_ == 0 || gJPhase_ == 2) {
      if (gJPhase_ == 2 && now - gStateMs_ < 700) return;  // do not restart by accident
      gJPhase_ = 1;
      gJScore_ = 0;
      gJObsX_ = static_cast<float>(M5.Display.width()) + 20.0f;
      gJObsScored_ = false;
      gJLastMs_ = now;
      gJY_ = 0.0f;
      gJVy_ = 0.0f;
      gJJumps_ = 0;
    } else if (gJPhase_ == 1 && gJJumps_ < 2) {
      gJVy_ = gJJumps_ == 0 ? kJumpV0 : kJumpV1;  // a second tap in the air jumps again
      ++gJJumps_;
    }
  }
}

void MoonClockView::drawGamesPage(unsigned long now) {
  const uint16_t bg = canvas_.color565(16, 18, 30);
  const uint16_t white = canvas_.color565(240, 244, 250);
  const uint16_t dim = canvas_.color565(110, 118, 145);
  const uint16_t accent = canvas_.color565(255, 214, 130);
  const uint16_t track = canvas_.color565(34, 48, 72);
  canvas_.fillSprite(bg);
  const int32_t W = M5.Display.width();
  const int32_t cx = W / 2;
  canvas_.setTextDatum(middle_center);
  auto button = [&](const HitBox& hb, const char* label, uint16_t fill, bool ja) {
    const HitBox b = scaledRect(hb);
    canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 10, fill);
    canvas_.setFont(ja ? static_cast<const lgfx::IFont*>(&kJaFont16) : static_cast<const lgfx::IFont*>(&fonts::Font2));
    canvas_.setTextColor(white);
    canvas_.drawString(label, b.x + b.w / 2, b.y + b.h / 2);
  };
  auto arrow = [&](int32_t ax, int32_t ay, int dir, int32_t sz, uint16_t col) {
    switch (dir) {
      case 0: canvas_.fillTriangle(ax, ay - sz, ax - sz, ay + sz, ax + sz, ay + sz, col); break;
      case 1: canvas_.fillTriangle(ax, ay + sz, ax - sz, ay - sz, ax + sz, ay - sz, col); break;
      case 2: canvas_.fillTriangle(ax - sz, ay, ax + sz, ay - sz, ax + sz, ay + sz, col); break;
      default: canvas_.fillTriangle(ax + sz, ay, ax - sz, ay - sz, ax - sz, ay + sz, col); break;
    }
  };
  auto drawPet = [&](int32_t groundY, float hp, int32_t centerX) {
    const bool wasSleeping = sleeping_;
    sleeping_ = false;
    drawCharacter(now, centerX - 32, groundY, hp, false);
    sleeping_ = wasSleeping;
  };
  auto bubble = [&](const char* msg, int32_t by) {
    canvas_.setFont(&kJaFont16);
    const int32_t w = canvas_.textWidth(msg) + 18;
    canvas_.fillRoundRect(cx - w / 2, by, w, 26, 10, canvas_.color565(255, 255, 255));
    canvas_.setTextColor(canvas_.color565(40, 45, 70));
    canvas_.drawString(msg, cx, by + 13);
  };

  if (gameMode_ == 0) {
    canvas_.setFont(&kJaFont16);
    canvas_.setTextColor(dim);
    canvas_.drawString("ミニゲーム", cx, layoutY(70));
    button(kGameBtnA, "あっちむいてホイ", track, true);
    button(kGameBtnB, "タイミングジャンプ", track, true);
    canvas_.setFont(&kJaFont16);
    canvas_.setTextColor(dim);
    canvas_.drawString("かつときげんがあがるよ", cx, layoutY(278));
    canvas_.setTextDatum(top_left);
    drawPageDots(layoutY(346));
    return;
  }

  if (gameMode_ == 1) {
    const unsigned long el = now - gStateMs_;
    // Phase changes driven by time.
    if (gPhase_ == 1 && el >= 1300) {
      if (gJankenRes_ == 0) {
        gPhase_ = 0;
        gMsg_ = "あいこで…";
      } else {
        gPhase_ = 2;
        gMsg_ = gJankenRes_ > 0 ? "ゆびさして！" : "どっちむく？";
      }
      gStateMs_ = now;
    } else if (gPhase_ == 3 && el >= 1900) {
      const bool hit = gUserDir_ == gPetDir_;
      if (hit && gJankenRes_ > 0) {
        awardGameMood(4.0f);
        cheerStartMs_ = now;
        cheerUntilMs_ = now + 2500;
      }
      gPhase_ = 0;
      gMsg_ = "もういちど！";
      gStateMs_ = now;
    }
    float hp = 0.0f;
    if (now < cheerUntilMs_) hp = static_cast<float>(now % 700) / 700.0f;
    drawPet(layoutY(150), hp, cx);
    canvas_.setTextColor(white);
    // Status line.
    char line[48];
    const char* shown = gMsg_ != nullptr ? gMsg_ : "";
    if (gPhase_ == 1) {
      snprintf(line, sizeof(line), "ぼくは%s！", kHandName[gPetHand_]);
      bubble(line, layoutY(176));
      const char* res = gJankenRes_ > 0 ? "きみのかち！" : (gJankenRes_ < 0 ? "ぼくのかち！" : "あいこ！");
      bubble(res, layoutY(212));
    } else if (gPhase_ == 3) {
      const bool hit = gUserDir_ == gPetDir_;
      snprintf(line, sizeof(line), "%sをむいた！", kDirName[gPetDir_]);
      bubble(line, layoutY(176));
      arrow(cx, layoutY(236), gPetDir_, 10, accent);
      const char* res;
      if (hit && gJankenRes_ > 0) res = "あたり！やったー";
      else if (hit && gJankenRes_ < 0) res = "ざんねん…まけ";
      else res = gJankenRes_ > 0 ? "はずれ…" : "セーフ！";
      bubble(res, layoutY(262));
    } else {
      bubble(shown, layoutY(176));
      if (gPhase_ == 0) {
        for (int i = 0; i < 3; ++i) button(kHandBox[i], kHandName[i], track, true);
      } else if (gPhase_ == 2) {
        for (int i = 0; i < 4; ++i) {
          const HitBox b = scaledRect(kDirBox[i]);
          canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 10, track);
          arrow(b.x + b.w / 2, b.y + b.h / 2, i, 9, white);
        }
      }
    }
    button(kGameBack, "もどる", canvas_.color565(50, 56, 84), true);
    canvas_.setTextDatum(top_left);
    return;
  }

  // Timing jump: tap to jump over the posts that slide in from the right.
  const int32_t groundY = layoutY(250);
  const int32_t petCx = layoutX(120);
  if (gJPhase_ == 1) {
    const float dt = static_cast<float>(now - gJLastMs_) / 1000.0f;
    gJLastMs_ = now;
    const float speed = 120.0f + 8.0f * static_cast<float>(gJScore_);
    gJObsX_ -= (speed > 250.0f ? 250.0f : speed) * dt;
    if (gJJumps_ > 0) {
      gJY_ += gJVy_ * dt;
      gJVy_ -= kJumpGravity * dt;
      if (gJY_ <= 0.0f) {
        gJY_ = 0.0f;
        gJVy_ = 0.0f;
        gJJumps_ = 0;
      }
    }
    const float lift = gJY_;
    if (gJObsX_ < petCx - 40 && !gJObsScored_) {
      gJObsScored_ = true;
      ++gJScore_;
    }
    if (gJObsX_ > petCx - 9 && gJObsX_ < petCx + 9 && lift < 14.0f) {
      gJPhase_ = 2;
      gStateMs_ = now;
      if (gJScore_ > gJBest_) gJBest_ = gJScore_;
      awardGameMood(static_cast<float>(gJScore_ / 3 > 5 ? 5 : gJScore_ / 3));
      Serial.printf("[game] jump score %d\n", gJScore_);
    }
    if (gJObsX_ < -12) {
      gJObsX_ = static_cast<float>(W) + 20.0f + static_cast<float>(random(120));
      gJObsScored_ = false;
    }
  }
  liftOverride_ = gJY_;
  drawPet(groundY, gJY_ > 2.0f ? 0.5f : 0.0f, petCx);  // drawn where the hit test expects it
  liftOverride_ = -1.0f;
  // Ground and the post.
  canvas_.drawFastHLine(layoutX(40), groundY + 6, layoutX(346) - layoutX(40), canvas_.color565(90, 98, 120));
  if (gJPhase_ != 0) {
    const int32_t ox = static_cast<int32_t>(gJObsX_);
    if (ox > -12 && ox < W + 12) {
      canvas_.fillRect(ox - 4, groundY - 16, 8, 22, canvas_.color565(220, 70, 60));
      canvas_.fillRect(ox - 4, groundY - 16, 8, 5, accent);
    }
  }
  canvas_.setFont(&fonts::Font4);
  canvas_.setTextColor(accent);
  char sc[24];
  snprintf(sc, sizeof(sc), "SCORE %d", gJScore_);
  canvas_.drawString(sc, cx, layoutY(70));
  canvas_.setFont(&fonts::Font2);
  canvas_.setTextColor(dim);
  snprintf(sc, sizeof(sc), "BEST %d", gJBest_);
  canvas_.drawString(sc, cx, layoutY(98));
  canvas_.setFont(&kJaFont16);
  canvas_.setTextColor(white);
  if (gJPhase_ == 0) {
    bubble("タップでスタート！", layoutY(150));
  } else if (gJPhase_ == 2) {
    bubble("ぶつかった…もういちど？", layoutY(150));
  }
  button(kGameBack, "もどる", canvas_.color565(50, 56, 84), true);
  canvas_.setTextDatum(top_left);
}


// ---- Seasonal decorations and souvenirs ---------------------------------------------
void MoonClockView::drawEventDeco(unsigned long now, int event, int32_t gx, int32_t gy) {
  auto& c = canvas_;
  const uint16_t white = c.color565(250, 250, 245);
  switch (event) {
    case 1: {  // kagami mochi
      c.fillEllipse(gx, gy - 4, 17, 6, white);
      c.fillEllipse(gx, gy - 13, 12, 5, white);
      c.fillCircle(gx, gy - 21, 5, c.color565(240, 130, 40));
      c.fillRect(gx - 8, gy - 28, 16, 3, c.color565(70, 150, 70));
      break;
    }
    case 2: {  // setsubun: a box of beans
      c.fillRect(gx - 12, gy - 14, 24, 14, c.color565(200, 150, 80));
      c.drawRect(gx - 12, gy - 14, 24, 14, c.color565(120, 80, 40));
      for (int i = 0; i < 5; ++i) c.fillCircle(gx - 8 + i * 4, gy - 16 + (i & 1), 2, c.color565(240, 225, 170));
      break;
    }
    case 3: {  // valentine: chocolate heart
      drawHeart(gx, gy - 12, c.color565(110, 60, 40));
      drawHeart(gx + 10, gy - 22, c.color565(255, 120, 160));
      break;
    }
    case 4: {  // hinamatsuri: peach blossoms
      for (int k = 0; k < 5; ++k) {
        const float a = static_cast<float>(k) * 1.2566f;
        c.fillCircle(gx + static_cast<int32_t>(cosf(a) * 6.0f), gy - 14 + static_cast<int32_t>(sinf(a) * 6.0f), 4,
                     c.color565(255, 170, 200));
      }
      c.fillCircle(gx, gy - 14, 3, c.color565(255, 225, 120));
      c.drawFastVLine(gx, gy - 8, 8, c.color565(110, 80, 50));
      break;
    }
    case 5: {  // koinobori
      c.drawFastVLine(gx - 14, gy - 44, 44, c.color565(150, 120, 80));
      const int32_t sway = static_cast<int32_t>(sinf(static_cast<float>(now) * 0.004f) * 2.0f);
      c.fillEllipse(gx + 2 + sway, gy - 38, 14, 6, c.color565(230, 70, 70));
      c.fillTriangle(gx + 16 + sway, gy - 38, gx + 26 + sway, gy - 44, gx + 26 + sway, gy - 32, c.color565(230, 70, 70));
      c.fillEllipse(gx + 2 + sway, gy - 26, 14, 6, c.color565(70, 130, 230));
      c.fillTriangle(gx + 16 + sway, gy - 26, gx + 26 + sway, gy - 32, gx + 26 + sway, gy - 20, c.color565(70, 130, 230));
      c.fillCircle(gx - 8 + sway, gy - 39, 1, white);
      c.fillCircle(gx - 8 + sway, gy - 27, 1, white);
      break;
    }
    case 6: {  // tanabata: a bamboo with wish strips
      c.drawLine(gx, gy, gx + 6, gy - 54, c.color565(70, 150, 80));
      c.drawLine(gx + 1, gy, gx + 7, gy - 54, c.color565(70, 150, 80));
      static const uint16_t kStrip[4] = {0xF81F, 0xFFE0, 0x07FF, 0xFD20};
      for (int k = 0; k < 4; ++k) {
        const int32_t sx = gx + (k & 1 ? 10 : -10);
        const int32_t sy = gy - 46 + k * 11;
        c.fillRect(sx - 2, sy, 5, 12, kStrip[k]);
        c.drawLine(gx + 2 + k, sy + 2, sx, sy, c.color565(90, 120, 90));
      }
      break;
    }
    case 7: {  // moon viewing: dango and pampas grass
      c.fillCircle(gx - 4, gy - 4, 5, white);
      c.fillCircle(gx + 6, gy - 4, 5, white);
      c.fillCircle(gx + 1, gy - 12, 5, white);
      c.drawLine(gx + 16, gy, gx + 12, gy - 28, c.color565(200, 180, 110));
      c.drawLine(gx + 17, gy, gx + 18, gy - 30, c.color565(200, 180, 110));
      c.drawLine(gx + 18, gy, gx + 24, gy - 26, c.color565(200, 180, 110));
      break;
    }
    case 8: {  // halloween pumpkin
      c.fillEllipse(gx, gy - 11, 14, 11, c.color565(240, 130, 30));
      c.fillRect(gx - 2, gy - 25, 4, 5, c.color565(70, 120, 50));
      c.fillTriangle(gx - 7, gy - 14, gx - 3, gy - 14, gx - 5, gy - 18, c.color565(60, 30, 10));
      c.fillTriangle(gx + 3, gy - 14, gx + 7, gy - 14, gx + 5, gy - 18, c.color565(60, 30, 10));
      c.fillRect(gx - 6, gy - 8, 12, 3, c.color565(60, 30, 10));
      break;
    }
    case 9: {  // christmas tree
      c.fillRect(gx - 2, gy - 6, 4, 6, c.color565(110, 70, 40));
      c.fillTriangle(gx, gy - 34, gx - 14, gy - 16, gx + 14, gy - 16, c.color565(40, 140, 70));
      c.fillTriangle(gx, gy - 22, gx - 17, gy - 4, gx + 17, gy - 4, c.color565(30, 120, 60));
      const bool blink = (now / 500) % 2 == 0;
      c.fillCircle(gx - 7, gy - 10, 2, blink ? c.color565(255, 80, 80) : c.color565(255, 220, 90));
      c.fillCircle(gx + 6, gy - 14, 2, blink ? c.color565(255, 220, 90) : c.color565(255, 80, 80));
      c.fillCircle(gx, gy - 24, 2, c.color565(120, 180, 255));
      c.fillTriangle(gx, gy - 42, gx - 4, gy - 35, gx + 4, gy - 35, c.color565(255, 225, 80));
      break;
    }
    case 10: {  // new year's eve: a bowl of soba
      c.fillRect(gx - 12, gy - 10, 24, 10, c.color565(200, 60, 60));
      c.fillEllipse(gx, gy - 10, 12, 3, c.color565(230, 200, 150));
      c.drawLine(gx - 8, gy - 12, gx + 8, gy - 9, c.color565(150, 120, 80));
      c.drawLine(gx - 8, gy - 9, gx + 8, gy - 12, c.color565(150, 120, 80));
      c.drawLine(gx + 4, gy - 16, gx + 10, gy - 30, c.color565(200, 170, 110));
      c.drawLine(gx + 7, gy - 16, gx + 13, gy - 30, c.color565(200, 170, 110));
      break;
    }
    default: break;
  }
}

void MoonClockView::drawSouvenirIcon(int item, int32_t cx, int32_t cy, int32_t s) {
  auto& c = canvas_;
  const int32_t u = s;  // radius
  switch (item) {
    case 0:  // mikan
      c.fillCircle(cx, cy + u / 6, u * 9 / 10, c.color565(250, 150, 30));
      c.fillTriangle(cx - 1, cy - u * 3 / 4, cx + u / 2, cy - u, cx + u / 4, cy - u / 3, c.color565(70, 160, 60));
      break;
    case 1:  // acorn
      c.fillEllipse(cx, cy + u / 4, u * 3 / 4, u, c.color565(160, 100, 50));
      c.fillEllipse(cx, cy - u / 3, u * 4 / 5, u / 2, c.color565(110, 70, 40));
      break;
    case 2:  // sunflower
      for (int k = 0; k < 8; ++k) {
        const float a = static_cast<float>(k) * 0.7854f;
        c.fillCircle(cx + static_cast<int32_t>(cosf(a) * u * 0.7f), cy + static_cast<int32_t>(sinf(a) * u * 0.7f),
                     u / 3 + 1, c.color565(255, 210, 40));
      }
      c.fillCircle(cx, cy, u / 2, c.color565(110, 70, 30));
      break;
    case 3:  // shell
      c.fillTriangle(cx, cy + u, cx - u, cy - u / 3, cx + u, cy - u / 3, c.color565(250, 180, 190));
      c.fillCircle(cx, cy - u / 3, u, c.color565(250, 190, 200));
      c.drawLine(cx, cy + u, cx - u / 2, cy - u / 2, c.color565(210, 130, 150));
      c.drawLine(cx, cy + u, cx + u / 2, cy - u / 2, c.color565(210, 130, 150));
      c.drawLine(cx, cy + u, cx, cy - u / 2, c.color565(210, 130, 150));
      break;
    case 4:  // star fragment
      c.fillTriangle(cx, cy - u, cx - u * 9 / 10, cy + u * 2 / 3, cx + u * 9 / 10, cy + u * 2 / 3, c.color565(255, 225, 90));
      c.fillTriangle(cx, cy + u, cx - u * 9 / 10, cy - u * 2 / 3, cx + u * 9 / 10, cy - u * 2 / 3, c.color565(255, 225, 90));
      break;
    case 5:  // four-leaf clover
      c.fillCircle(cx - u / 2, cy - u / 2, u / 2 + 1, c.color565(60, 180, 90));
      c.fillCircle(cx + u / 2, cy - u / 2, u / 2 + 1, c.color565(60, 180, 90));
      c.fillCircle(cx - u / 2, cy + u / 2, u / 2 + 1, c.color565(60, 180, 90));
      c.fillCircle(cx + u / 2, cy + u / 2, u / 2 + 1, c.color565(60, 180, 90));
      break;
    case 6:  // pretty stone
      c.fillEllipse(cx, cy + u / 4, u, u * 3 / 4, c.color565(150, 155, 170));
      c.fillEllipse(cx - u / 3, cy, u / 3, u / 4, c.color565(210, 215, 230));
      break;
    case 7:  // feather
      c.fillEllipse(cx, cy, u / 2, u, c.color565(110, 170, 240));
      c.drawLine(cx - u / 2, cy + u, cx + u / 3, cy - u, c.color565(60, 100, 170));
      break;
    case 8:  // ticket
      c.fillRect(cx - u, cy - u * 2 / 3, u * 2, u * 4 / 3, c.color565(240, 225, 170));
      c.fillCircle(cx - u, cy, u / 4, c.color565(16, 18, 30));
      c.fillCircle(cx + u, cy, u / 4, c.color565(16, 18, 30));
      c.drawFastHLine(cx - u / 2, cy, u, c.color565(150, 110, 70));
      break;
    case 9:  // flower
      for (int k = 0; k < 5; ++k) {
        const float a = static_cast<float>(k) * 1.2566f;
        c.fillCircle(cx + static_cast<int32_t>(cosf(a) * u * 0.6f), cy + static_cast<int32_t>(sinf(a) * u * 0.6f),
                     u / 2, c.color565(255, 150, 190));
      }
      c.fillCircle(cx, cy, u / 3, c.color565(255, 225, 100));
      break;
    case 10:  // bell
      c.fillCircle(cx, cy, u * 4 / 5, c.color565(250, 200, 60));
      c.fillRect(cx - u / 2, cy - u, u, u / 3, c.color565(200, 50, 50));
      c.fillCircle(cx, cy + u / 2, 2, c.color565(120, 90, 20));
      break;
    default:  // wind chime
      c.fillCircle(cx, cy - u / 4, u * 4 / 5, c.color565(170, 230, 255));
      c.fillRect(cx - u, cy - u / 4, u * 2, u, c.color565(16, 18, 30));
      c.drawFastVLine(cx, cy + u / 2, u / 2, c.color565(120, 200, 230));
      c.fillRect(cx - 2, cy + u, 5, u / 2, c.color565(255, 190, 220));
      break;
  }
}

void MoonClockView::eventTestStep(unsigned long now) {
  // Cycle through the events 1..10, then an outing, then back to the real thing.
  eventTestStep_ = (eventTestStep_ + 1) % 12;
  if (eventTestStep_ >= 1 && eventTestStep_ <= 10) {
    eventOverride_ = static_cast<int8_t>(eventTestStep_);
    eventMsgUntilMs_ = now + 9000;
  } else if (eventTestStep_ == 11) {
    eventOverride_ = -1;
    eventMsgUntilMs_ = 0;
    outingPhase_ = 1;
    outingMs_ = now;
    outingAwayMs_ = 4000;
    outingTest_ = true;
  } else {
    eventOverride_ = -1;
    eventMsgUntilMs_ = 0;
    eventTestStep_ = 0;
  }
  Serial.printf("[event] test step %d\n", eventTestStep_);
}


// ---- Step goal and 7-day record page ---------------------------------------------
namespace {
const HitBox kGoalMinus = {88, 292, 90, 34};
const HitBox kGoalPlus = {208, 292, 90, 34};
}  // namespace

void MoonClockView::stepsTap(int32_t x, int32_t y, unsigned long now) {
  (void)now;
  if (hitRect(kGoalMinus, x, y) && goalSteps_ > 1000) {
    goalSteps_ -= 1000;
    careDirty_ = true;
  } else if (hitRect(kGoalPlus, x, y) && goalSteps_ < 30000) {
    goalSteps_ += 1000;
    careDirty_ = true;
  }
}

void MoonClockView::drawStepsPage(unsigned long now) {
  (void)now;
  const uint16_t bg = canvas_.color565(16, 18, 30);
  const uint16_t white = canvas_.color565(240, 244, 250);
  const uint16_t dim = canvas_.color565(110, 118, 145);
  const uint16_t accent = canvas_.color565(255, 214, 130);
  const uint16_t barBlue = canvas_.color565(70, 130, 200);
  const uint16_t track = canvas_.color565(34, 48, 72);
  canvas_.fillSprite(bg);
  const int32_t cx = M5.Display.width() / 2;
  canvas_.setTextDatum(middle_center);
  canvas_.setFont(&kJaFont16);
  canvas_.setTextColor(dim);
  canvas_.drawString("ほすう", cx, layoutY(46));

  // Bars: the last 7 days (today at the right), with the goal as a dashed line.
  uint32_t shown[7];
  for (int i = 0; i < 7; ++i) shown[i] = (histValid_ & (1u << i)) ? hist7_[i] : 0;
  if (stepsValid_) shown[6] = todaySteps_;
  uint32_t top = goalSteps_;
  for (int i = 0; i < 7; ++i) if (shown[i] > top) top = shown[i];
  top = top + top / 5;  // headroom
  const int32_t chartTop = layoutY(84);
  const int32_t chartBottom = layoutY(214);
  const int32_t chartH = chartBottom - chartTop;
  const int32_t barW = static_cast<int32_t>(26 * layoutScale());
  const int32_t pitch = static_cast<int32_t>(40 * layoutScale());
  static const char* const kWd[7] = {"S", "M", "T", "W", "T", "F", "S"};
  for (int i = 0; i < 7; ++i) {
    const int32_t bx = cx + (i - 3) * pitch - barW / 2;
    canvas_.fillRoundRect(bx, chartTop, barW, chartH, 4, track);
    const int32_t bh = static_cast<int32_t>(static_cast<uint64_t>(shown[i]) * chartH / top);
    const bool reached = shown[i] >= goalSteps_;
    if (bh > 0) {
      canvas_.fillRoundRect(bx, chartBottom - bh, barW, bh, 4, reached ? accent : barBlue);
    }
    if (i == 6) canvas_.drawRoundRect(bx - 1, chartTop - 1, barW + 2, chartH + 2, 4, white);
    const int wd = (histTodayWd_ + i - 6 + 7) % 7;
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(i == 6 ? white : dim);
    canvas_.drawString(kWd[wd], bx + barW / 2, chartBottom + 12);
  }
  const int32_t goalY = chartBottom - static_cast<int32_t>(static_cast<uint64_t>(goalSteps_) * chartH / top);
  for (int32_t x = cx - 3 * pitch - barW; x < cx + 3 * pitch + barW; x += 8) {
    canvas_.drawFastHLine(x, goalY, 4, canvas_.color565(255, 120, 120));
  }

  char t[24];
  snprintf(t, sizeof(t), stepsValid_ ? "%u / %u" : "-- / %u",
           static_cast<unsigned>(todaySteps_), static_cast<unsigned>(goalSteps_));
  if (stepsValid_) {
    snprintf(t, sizeof(t), "%u / %u", static_cast<unsigned>(todaySteps_), static_cast<unsigned>(goalSteps_));
  } else {
    snprintf(t, sizeof(t), "-- / %u", static_cast<unsigned>(goalSteps_));
  }
  canvas_.setFont(&fonts::Font4);
  canvas_.setTextColor(todaySteps_ >= goalSteps_ && stepsValid_ ? accent : white);
  canvas_.drawString(t, cx, layoutY(258));
  auto btn = [&](const HitBox& hb, const char* label) {
    const HitBox b = scaledRect(hb);
    canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 10, track);
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(white);
    canvas_.drawString(label, b.x + b.w / 2, b.y + b.h / 2);
  };
  btn(kGoalMinus, "GOAL -1000");
  btn(kGoalPlus, "GOAL +1000");
  canvas_.setTextDatum(top_left);
  drawPageDots(layoutY(346));
}


// ---- Pet encyclopedia page -------------------------------------------------------
namespace {
constexpr int kDexCount = 32;
constexpr int kDexPerPage = 16;
const char* const kDexNames[kDexCount] = {"Clawd", "うさぎ", "ロボ", "ひつじ", "くま", "コウモリ", "キノコ", "ドクロねこ", "あかパーカー", "むらさきパーカー",
                                        "ちびゴースト", "レッサーパンダ", "プリン", "ハリネズミ", "おにぎり", "ブリキのロボット",
                                        "みず H2O", "にさんかたんそ CO2", "ちっそ N2", "えんかすいそ HCl",
                                        "すいさんかナトリウム NaOH", "アンモニア NH3", "ベンゼン C6H6",
                                        "かさんかすいそ H2O2", "しゅうさんエステル", "しょうのう", "エタノール",
                                        "オゾン O3", "フラーレン C60", "りゅうかすいそ H2S", "しょうさんカリウム", "すいしょう SiO2"};
const char* dexHint(int i) {
  if (i == 0) return "さいしょからいっしょ";
  if (i == 5 || i == 6 || i == 7) return "3にちのきげんが30みまんでしんか";
  if (i == 9) return "3にちのきげんが15いかでしんか";
  if (i == 8) return "3にちのきげんが70いじょうでしんか";
  return "3にちのきげんが30いじょうであえる";
}
const HitBox kDexPrev = {58, 26, 44, 36};
const HitBox kDexNext = {284, 26, 44, 36};
HitBox dexCell(int i) {
  static const int16_t kCx[4] = {88, 158, 228, 298};
  return {kCx[i % 4] - 34, 60 + (i / 4) * 50, 68, 46};
}
}  // namespace

void MoonClockView::dexTap(int32_t x, int32_t y, unsigned long now) {
  (void)now;
  if (hitRect(kDexPrev, x, y) || hitRect(kDexNext, x, y)) {
    dexPage_ = static_cast<uint8_t>((dexPage_ + 1) % 3);  // 2 pet pages and the souvenirs
    return;
  }
  if (dexPage_ == 2) {
    for (int c = 0; c < 12; ++c) {
      if (hitRect(dexCell(c), x, y)) {
        svSel_ = static_cast<int8_t>(c);
        return;
      }
    }
    return;
  }
  for (int c = 0; c < kDexPerPage; ++c) {
    const int i = dexPage_ * kDexPerPage + c;
    if (i < kDexCount && hitRect(dexCell(c), x, y)) {
      dexSel_ = static_cast<int8_t>(i);
      return;
    }
  }
}

void MoonClockView::drawDexPage(unsigned long now) {
  (void)now;
  const uint16_t bg = canvas_.color565(16, 18, 30);
  const uint16_t white = canvas_.color565(240, 244, 250);
  const uint16_t dim = canvas_.color565(110, 118, 145);
  const uint16_t accent = canvas_.color565(255, 214, 130);
  const uint16_t track = canvas_.color565(28, 34, 56);
  const uint16_t shadow = canvas_.color565(58, 64, 88);
  canvas_.fillSprite(bg);
  if (dexPage_ == 2) {
    const int32_t scx = M5.Display.width() / 2;
    int got = 0;
    for (int i = 0; i < 12; ++i) if (souvenirMask_ & (1u << i)) ++got;
    canvas_.setTextDatum(middle_center);
    canvas_.setFont(&kJaFont16);
    canvas_.setTextColor(dim);
    canvas_.drawString("おみやげ", scx - static_cast<int32_t>(26 * layoutScale()), layoutY(46));
    char sc[12];
    snprintf(sc, sizeof(sc), "%d/12", got);
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(accent);
    canvas_.drawString(sc, scx + static_cast<int32_t>(34 * layoutScale()), layoutY(46));
    canvas_.setFont(&fonts::Font4);
    canvas_.setTextColor(accent);
    const HitBox spa = scaledRect(kDexPrev);
    const HitBox sna = scaledRect(kDexNext);
    canvas_.drawString("<", spa.x + spa.w / 2, spa.y + spa.h / 2);
    canvas_.drawString(">", sna.x + sna.w / 2, sna.y + sna.h / 2);
    for (int i = 0; i < 12; ++i) {
      const HitBox r = scaledRect(dexCell(i));
      const bool have = (souvenirMask_ & (1u << i)) != 0;
      canvas_.fillRoundRect(r.x, r.y, r.w, r.h, 8, track);
      if (i == svSel_) canvas_.drawRoundRect(r.x, r.y, r.w, r.h, 8, accent);
      if (have) {
        drawSouvenirIcon(i, r.x + r.w / 2, r.y + r.h / 2, r.h / 4 + 2);
      } else {
        canvas_.fillCircle(r.x + r.w / 2, r.y + r.h / 2, r.h / 5, shadow);
      }
    }
    const int sel = svSel_ < 0 || svSel_ >= 12 ? 0 : svSel_;
    canvas_.setFont(&kJaFont16);
    canvas_.setTextColor(white);
    canvas_.drawString((souvenirMask_ & (1u << sel)) ? kSouvenirNames[sel] : "???", scx, layoutY(276));
    canvas_.setTextColor(dim);
    canvas_.drawString("あるいてもらってくるよ", scx, layoutY(300));
    canvas_.setTextDatum(top_left);
    drawPageDots(layoutY(334));
    return;
  }
  const int32_t cx = M5.Display.width() / 2;
  int seen = 0;
  for (int i = 0; i < kDexCount; ++i) {
    if (dexSeen_ & (1UL << i)) ++seen;
  }
  canvas_.setTextDatum(middle_center);
  canvas_.setFont(&kJaFont16);
  canvas_.setTextColor(dim);
  canvas_.drawString("ずかん", cx - static_cast<int32_t>(26 * layoutScale()), layoutY(46));
  char cnt[12];
  snprintf(cnt, sizeof(cnt), "%d/%d", seen, kDexCount);
  canvas_.setFont(&fonts::Font2);
  canvas_.setTextColor(accent);
  canvas_.drawString(cnt, cx + static_cast<int32_t>(30 * layoutScale()), layoutY(46));

  {
    // Page arrows beside the title.
    canvas_.setFont(&fonts::Font4);
    canvas_.setTextColor(accent);
    const HitBox pa = scaledRect(kDexPrev);
    const HitBox na = scaledRect(kDexNext);
    canvas_.drawString("<", pa.x + pa.w / 2, pa.y + pa.h / 2);
    canvas_.drawString(">", na.x + na.w / 2, na.y + na.h / 2);
  }
  for (int c = 0; c < kDexPerPage; ++c) {
    const int i = dexPage_ * kDexPerPage + c;
    if (i >= kDexCount) break;
    const HitBox r = scaledRect(dexCell(c));
    const bool known = (dexSeen_ & (1UL << i)) != 0;
    canvas_.fillRoundRect(r.x, r.y, r.w, r.h, 8, track);
    if (i == dexSel_) {
      canvas_.drawRoundRect(r.x, r.y, r.w, r.h, 8, accent);
    }
    if (i == 8 || i == 9) {
      const int hero = i - 8;
      const int32_t hs = r.h - 6 < kHeroH ? r.h - 6 : kHeroH;  // fit into the cell
      const int32_t hl = r.x + (r.w - hs) / 2;
      const int32_t ht = r.y + (r.h - hs) / 2;
      for (int32_t row = 0; row < hs; ++row) {
        for (int32_t col = 0; col < hs; ++col) {
          const uint8_t ix = kHeroIdx[hero][0][(row * kHeroH / hs) * kHeroW + col * kHeroW / hs];
          if (ix != 0) canvas_.drawPixel(hl + col, ht + row, known ? kHeroPal[hero][0][ix] : shadow);
        }
      }
      continue;
    }
    const int32_t left = r.x + (r.w - kClawdWidth) / 2;
    const int32_t top = r.y + (r.h - kClawdHeight) / 2;
    const ExtraPet* ep = extraPetOf(i);
    const uint8_t* idx = ep != nullptr ? ep->idx : nullptr;
    const uint16_t* pal = ep != nullptr ? ep->pal : nullptr;
    for (int32_t row = 0; row < kClawdHeight; ++row) {
      for (int32_t col = 0; col < kClawdWidth; ++col) {
        uint16_t px;
        if (i == 0) {
          px = kClawdPixels[row * kClawdWidth + col];
        } else {
          const uint8_t ix = idx[row * kClawdWidth + col];
          px = ix == 0 ? 0xFFFF : pal[ix];
        }
        if (px == 0xFFFF) continue;
        canvas_.drawPixel(left + col, top + row, known ? px : shadow);
      }
    }
  }

  const int sel = dexSel_ < 0 || dexSel_ >= kDexCount ? 0 : dexSel_;
  const bool known = (dexSeen_ & (1UL << sel)) != 0;
  canvas_.setFont(&kJaFont16);
  canvas_.setTextColor(white);
  canvas_.drawString(known ? kDexNames[sel] : "???", cx, layoutY(276));
  canvas_.setTextColor(dim);
  canvas_.drawString(dexHint(sel), cx, layoutY(300));
  canvas_.setTextDatum(top_left);
  drawPageDots(layoutY(334));
}

void MoonClockView::alarmTap(int32_t x, int32_t y, unsigned long now) {
  (void)now;
  if (alarmEditDay_ >= 0) {
    AlarmSlot& a = alarms_[alarmEditDay_];
    int h = a.hour;
    int m = a.minute;
    bool changed = true;
    if (hitRect(kAlEditBoxes[0], x, y)) h = (h + 23) % 24;
    else if (hitRect(kAlEditBoxes[1], x, y)) h = (h + 1) % 24;
    else if (hitRect(kAlEditBoxes[2], x, y)) m = (m + 55) % 60;
    else if (hitRect(kAlEditBoxes[3], x, y)) m = (m + 59) % 60;
    else if (hitRect(kAlEditBoxes[4], x, y)) m = (m + 1) % 60;
    else if (hitRect(kAlEditBoxes[5], x, y)) m = (m + 5) % 60;
    else changed = false;
    if (changed) {
      a.hour = static_cast<uint8_t>(h);
      a.minute = static_cast<uint8_t>(m);
      alarmDirty_ = true;
    } else if (hitRect(kAlEditBoxes[6], x, y)) {
      a.on = true;  // confirming a time switches that day's alarm on
      alarmEditDay_ = -1;
      alarmDirty_ = true;
    }
    lastFrameMs_ = 0;
    return;
  }
  for (int i = 0; i < 7; ++i) {
    const HitBox row = {kAlRowBox.x, kAlRowBox.y + 33 * i, kAlRowBox.w, kAlRowBox.h};
    if (!hitRect(row, x, y)) continue;
    const HitBox tog = {236, row.y, 86, row.h};
    if (hitRect(tog, x, y)) {
      alarms_[i].on = !alarms_[i].on;
      alarmDirty_ = true;
    } else {
      alarmEditDay_ = i;
    }
    break;
  }
  lastFrameMs_ = 0;
}

void MoonClockView::alarmTick(unsigned long now, uint32_t unixUtc, bool timeValid) {
  if (alarmSnoozing_ && static_cast<long>(now - snoozeUntilMs_) >= 0) {
    alarmSnoozing_ = false;
    alarmRinging_ = true;
    alarmAlert_ = true;
    alarmRingStartMs_ = now;
    alarmLastBeepMs_ = 0;
    Serial.println("[alarm] ringing again after snooze");
  }
  if (!timeValid) return;
  tm local = {};
  const time_t localRaw = static_cast<time_t>(
      static_cast<int64_t>(unixUtc) + static_cast<int64_t>(CLOCK_DISPLAY_UTC_OFFSET_MINUTES) * 60LL);
  gmtime_r(&localRaw, &local);
  const AlarmSlot& a = alarms_[local.tm_wday % 7];
  const int32_t key = static_cast<int32_t>(localRaw / 60);  // once per minute
  if (a.on && local.tm_hour == a.hour && local.tm_min == a.minute && key != lastAlarmKey_) {
    lastAlarmKey_ = key;
    alarmRinging_ = true;
    alarmAlert_ = true;
    alarmRingStartMs_ = now;
    alarmLastBeepMs_ = 0;
    alarmRingDay_ = static_cast<uint8_t>(local.tm_wday % 7);
    alarmSnoozing_ = false;
    snoozeCount_ = 0;
    Serial.printf("[alarm] ringing %02d:%02d\n", a.hour, a.minute);
  }
}

bool MoonClockView::alarmBeepDue(unsigned long now) {
  if (!alarmRinging_) return false;
  if (now - alarmRingStartMs_ >= 60000UL) {
    alarmRinging_ = false;
    return false;
  }
  if (alarmLastBeepMs_ == 0 || now - alarmLastBeepMs_ >= 2800UL) {
    alarmLastBeepMs_ = now;
    return true;
  }
  return false;
}

namespace {
const HitBox kSnoozeBtn = {56, 296, 130, 42};
const HitBox kStopBtn = {200, 296, 130, 42};
}  // namespace

int MoonClockView::alarmOverlayTap(int32_t x, int32_t y) const {
  if (hitRect(kSnoozeBtn, x, y)) return 1;
  if (hitRect(kStopBtn, x, y)) return 2;
  return 0;
}

void MoonClockView::drawAlarmOverlay(unsigned long now) {
  const bool flash = (now / 450) % 2 == 0;
  canvas_.fillSprite(flash ? canvas_.color565(255, 170, 70) : canvas_.color565(70, 40, 16));
  const int32_t cx = M5.Display.width() / 2;
  const uint16_t fg = flash ? canvas_.color565(50, 28, 10) : canvas_.color565(255, 200, 110);
  const AlarmSlot& a = alarms_[alarmRingDay_ % 7];
  char t[8];
  snprintf(t, sizeof(t), "%02d:%02d", a.hour, a.minute);
  canvas_.setTextDatum(middle_center);
  canvas_.setTextColor(fg);
  canvas_.setFont(&fonts::Font7);
  canvas_.drawString(t, cx, layoutY(70));
  // The pet hops around to wake you up.
  const float hp = static_cast<float>(now % 600) / 600.0f;
  const bool wasSleeping = sleeping_;
  sleeping_ = false;
  const int32_t groundY = layoutY(236);
  drawCharacter(now, cx - 32, groundY, hp, (now / 1800) % 2 == 0);
  sleeping_ = wasSleeping;
  // Speech bubble.
  {
    const char* msg = (now / 900) % 2 == 0 ? "おきて〜！" : "あさだよ〜！";
    canvas_.setFont(&kJaFont16);
    const int32_t w = canvas_.textWidth(msg) + 18;
    const int32_t h = 26;
    const int32_t bx = cx - w / 2;
    const int32_t by = layoutY(122);
    canvas_.fillRoundRect(bx, by, w, h, 10, canvas_.color565(255, 255, 255));
    canvas_.drawRoundRect(bx, by, w, h, 10, canvas_.color565(70, 80, 110));
    canvas_.setTextColor(canvas_.color565(40, 45, 70));
    canvas_.drawString(msg, cx, by + h / 2);
  }
  auto btn = [&](const HitBox& hb, const char* label, uint16_t fill, uint16_t tc) {
    const HitBox b = scaledRect(hb);
    canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 12, fill);
    canvas_.setFont(&fonts::Font4);
    canvas_.setTextColor(tc);
    canvas_.drawString(label, b.x + b.w / 2, b.y + b.h / 2);
  };
  char sn[16];
  snprintf(sn, sizeof(sn), snoozeCount_ > 0 ? "SNOOZE %d" : "SNOOZE", snoozeCount_);
  btn(kSnoozeBtn, sn, canvas_.color565(60, 90, 150), canvas_.color565(240, 244, 250));
  btn(kStopBtn, "STOP", canvas_.color565(210, 60, 50), canvas_.color565(255, 255, 255));
  canvas_.setFont(&fonts::Font2);
  canvas_.setTextColor(fg);
  canvas_.drawString("A: SNOOZE   B: STOP", cx, layoutY(352));
  canvas_.setTextDatum(top_left);
}

void MoonClockView::settingsTap(int32_t x, int32_t y, unsigned long now) {
  if (hitRect(kSetBoxes[0], x, y)) {
    beginTimeEdit(lastUnix_, lastUnixValid_, now);
  } else if (hitRect(kSetBoxes[1], x, y)) {
    excessKcal_ = 0.0f;
    bodyDirty_ = true;
    resetFlashMs_ = now;
    Serial.println("[moon] body reset");
  } else if (hitRect(kCareTestBox, x, y)) {
    careTestStep(now);
  } else if (hitRect(kEventTestBox, x, y)) {
    eventTestStep(now);
  } else if (hitRect(kPetTestBox, x, y)) {
    // Preview: pets 0..9 one by one, then the sleeping pose, then back to the real pet.
    petTestStep_ = (petTestStep_ + 1) % 35;
    if (petTestStep_ <= 31) {
      petOverride_ = static_cast<int8_t>(petTestStep_);
      sleepPreview_ = false;
    } else if (petTestStep_ == 32) {
      sleepPreview_ = true;
    } else if (petTestStep_ == 33) {
      sleepPreview_ = false;
      eggPreview_ = true;  // touch the egg to see the hatching
      petOverride_ = -1;
    } else {
      sleepPreview_ = false;
      eggPreview_ = false;
      petOverride_ = -1;
      petTestStep_ = 0;
    }
    Serial.printf("[pet] test step %d\n", petTestStep_);
  } else if (hitRect(kSetBoxes[3], x, y)) {
    mood_ = 50.0f;
    careDirty_ = true;
    moodFlashMs_ = now;
    Serial.println("[moon] mood reset");
  } else if (hitRect(kSetBoxes[2], x, y)) {
    wifiReconnectReq_ = true;
    wifiFlashMs_ = now;
    Serial.println("[moon] wifi reconnect requested");
  }
  lastFrameMs_ = 0;
}

void MoonClockView::drawAlarmPage(unsigned long now) {
  (void)now;
  const uint16_t bg = canvas_.color565(16, 18, 30);
  const uint16_t white = canvas_.color565(240, 244, 250);
  const uint16_t dim = canvas_.color565(110, 118, 145);
  const uint16_t accent = canvas_.color565(255, 214, 130);
  const uint16_t track = canvas_.color565(34, 48, 72);
  canvas_.fillSprite(bg);
  const int32_t cx = M5.Display.width() / 2;
  static const char* const kDays[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  canvas_.setTextDatum(middle_center);

  if (alarmEditDay_ >= 0) {
    const AlarmSlot& a = alarms_[alarmEditDay_];
    char t[8];
    snprintf(t, sizeof(t), "%02d:%02d", a.hour, a.minute);
    canvas_.setFont(&fonts::Font4);
    canvas_.setTextColor(accent);
    canvas_.drawString(kDays[alarmEditDay_], cx, layoutY(52));
    canvas_.setFont(&fonts::Font7);
    canvas_.setTextColor(white);
    canvas_.drawString(t, cx, layoutY(100));
    auto btn = [&](int i, const char* label, uint16_t fill, uint16_t tc, const lgfx::IFont* f) {
      const HitBox b = scaledRect(kAlEditBoxes[i]);
      canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 10, fill);
      canvas_.setFont(f);
      canvas_.setTextColor(tc);
      canvas_.drawString(label, b.x + b.w / 2, b.y + b.h / 2);
    };
    btn(0, "H -", track, white, &fonts::Font2);
    btn(1, "H +", track, white, &fonts::Font2);
    btn(2, "-5", track, white, &fonts::Font2);
    btn(3, "-1", track, white, &fonts::Font2);
    btn(4, "+1", track, white, &fonts::Font2);
    btn(5, "+5", track, white, &fonts::Font2);
    btn(6, "OK", accent, canvas_.color565(16, 20, 28), &fonts::Font4);
    canvas_.setTextDatum(top_left);
    drawPageDots(layoutY(334));
    return;
  }

  canvas_.setFont(&fonts::Font2);
  canvas_.setTextColor(dim);
  canvas_.drawString("ALARM", cx, layoutY(46));
  for (int i = 0; i < 7; ++i) {
    const AlarmSlot& a = alarms_[i];
    const int32_t ry = kAlRowBox.y + 33 * i;
    const int32_t midY = layoutY(static_cast<float>(ry) + 16.0f);
    uint16_t dayCol = white;
    if (i == 0) dayCol = canvas_.color565(255, 130, 130);
    if (i == 6) dayCol = canvas_.color565(130, 180, 255);
    canvas_.setFont(&fonts::Font4);
    canvas_.setTextDatum(middle_left);
    canvas_.setTextColor(a.on ? dayCol : dim);
    canvas_.drawString(kDays[i], layoutX(84), midY);
    char t[8];
    snprintf(t, sizeof(t), "%02d:%02d", a.hour, a.minute);
    canvas_.setTextDatum(middle_center);
    canvas_.setTextColor(a.on ? white : dim);
    canvas_.drawString(t, layoutX(190), midY);
    const int32_t pw = static_cast<int32_t>(56 * layoutScale());
    const int32_t ph = static_cast<int32_t>(24 * layoutScale());
    const int32_t px = layoutX(250);
    canvas_.fillRoundRect(px, midY - ph / 2, pw, ph, ph / 2,
                          a.on ? canvas_.color565(60, 170, 100) : canvas_.color565(60, 66, 86));
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(white);
    canvas_.drawString(a.on ? "ON" : "OFF", px + pw / 2, midY);
  }
  canvas_.setTextDatum(top_left);
  drawPageDots(layoutY(334));
}

void MoonClockView::drawSettingsPage(unsigned long now) {
  canvas_.fillSprite(canvas_.color565(16, 18, 30));
  const int32_t cx = M5.Display.width() / 2;
  const uint16_t white = canvas_.color565(240, 244, 250);
  const uint16_t dim = canvas_.color565(110, 118, 145);
  const uint16_t accent = canvas_.color565(255, 214, 130);
  canvas_.setTextDatum(middle_center);
  canvas_.setFont(&fonts::Font4);
  canvas_.setTextColor(accent);
  canvas_.drawString("SETTINGS", cx, layoutY(62));

  auto button = [&](int i, const char* label, uint16_t fill, uint16_t textCol) {
    const HitBox b = scaledRect(kSetBoxes[i]);
    canvas_.fillRoundRect(b.x, b.y, b.w, b.h, 12, fill);
    canvas_.setFont(&fonts::Font4);
    canvas_.setTextColor(textCol);
    canvas_.drawString(label, b.x + b.w / 2, b.y + b.h / 2);
  };
  button(0, "SET TIME", canvas_.color565(40, 90, 170), white);
  const bool flash = resetFlashMs_ != 0 && now - resetFlashMs_ < 1200;
  button(1, flash ? "SLIM!" : "RESET BODY",
         flash ? canvas_.color565(40, 140, 90) : canvas_.color565(60, 50, 80), white);

  const bool wifiFlash = wifiFlashMs_ != 0 && now - wifiFlashMs_ < 3000;
  const bool moodFlash = moodFlashMs_ != 0 && now - moodFlashMs_ < 1200;
  button(3, moodFlash ? "CALM!" : "RESET MOOD",
         moodFlash ? canvas_.color565(40, 140, 90) : canvas_.color565(110, 60, 100), white);
  button(2, wifiFlash ? "CONNECTING..." : "WI-FI RECONNECT",
         wifiFlash ? canvas_.color565(40, 140, 90) : canvas_.color565(40, 110, 120), white);
  // Wi-Fi status: which network we are on.
  canvas_.setFont(&kJaFont16);
  canvas_.setTextColor(white);
  char fit[48];
  strncpy(fit, netLine1_, sizeof(fit) - 1);
  fit[sizeof(fit) - 1] = '\0';
  const int32_t maxW = static_cast<int32_t>(260 * layoutScale());
  size_t len = strlen(fit);
  while (len > 0 && canvas_.textWidth(fit) > maxW) {
    --len;
    while (len > 0 && (static_cast<uint8_t>(fit[len]) & 0xC0) == 0x80) {
      --len;
    }
    fit[len] = '\0';
  }
  {
    const HitBox t = scaledRect(kCareTestBox);
    canvas_.fillRoundRect(t.x, t.y, t.w, t.h, 12, canvas_.color565(70, 62, 100));
    canvas_.setFont(&fonts::Font4);
    canvas_.setTextColor(white);
    static const char* const kLabels[4] = {"CARE", "HUNGRY", "POOP", "SICK"};
    canvas_.setFont(&fonts::Font2);
    canvas_.drawString(kLabels[careTestStep_ % 4], t.x + t.w / 2, t.y + t.h / 2);
    const HitBox pt = scaledRect(kPetTestBox);
    canvas_.fillRoundRect(pt.x, pt.y, pt.w, pt.h, 12, canvas_.color565(70, 62, 100));
    char plabel[16];
    if (petOverride_ >= 0) {
      snprintf(plabel, sizeof(plabel), "PET %d", petOverride_);
    } else if (sleepPreview_) {
      snprintf(plabel, sizeof(plabel), "SLEEP");
    } else if (eggPreview_) {
      snprintf(plabel, sizeof(plabel), "EGG");
    } else {
      snprintf(plabel, sizeof(plabel), "PET");
    }
    canvas_.drawString(plabel, pt.x + pt.w / 2, pt.y + pt.h / 2);
    {
      const HitBox et = scaledRect(kEventTestBox);
      canvas_.fillRoundRect(et.x, et.y, et.w, et.h, 12, canvas_.color565(70, 62, 100));
      char elabel[12];
      if (eventOverride_ >= 0) snprintf(elabel, sizeof(elabel), "EVT %d", eventOverride_);
      else if (outingTest_) snprintf(elabel, sizeof(elabel), "OUT");
      else snprintf(elabel, sizeof(elabel), "EVENT");
      canvas_.drawString(elabel, et.x + et.w / 2, et.y + et.h / 2);
    }
    canvas_.setFont(&kJaFont16);
    canvas_.setTextColor(white);
  }
  canvas_.drawString(fit, cx, layoutY(284));
  canvas_.setFont(&fonts::Font2);
  canvas_.setTextColor(dim);
  canvas_.drawString(netLine2_, cx, layoutY(308));
  canvas_.setTextDatum(top_left);
  drawPageDots(layoutY(338));
}


void MoonClockView::drawLeafPile(int percent) {
  if (percent <= 0) {
    return;
  }
  const int32_t w = M5.Display.width();
  const int32_t h = M5.Display.height();
  const float cxf = static_cast<float>(w) * 0.5f;
  const float cyf = static_cast<float>(h) * 0.5f;
  const float rad = static_cast<float>(w < h ? w : h) * 0.5f;
  const int32_t baseTop = h - h * percent / 100;
  const uint16_t body[3] = {canvas_.color565(150, 70, 30), canvas_.color565(172, 92, 36),
                            canvas_.color565(132, 58, 28)};
  const uint16_t leaves[4] = {canvas_.color565(205, 48, 32), canvas_.color565(246, 204, 52),
                              canvas_.color565(236, 142, 46), canvas_.color565(168, 84, 36)};
  for (int32_t x = 0; x < w; ++x) {
    const float dx = static_cast<float>(x) - cxf;
    const float inside = rad * rad - dx * dx;
    if (inside <= 0.0f) {
      continue;
    }
    const int32_t bottom = static_cast<int32_t>(cyf + sqrtf(inside));
    const int32_t top = baseTop - static_cast<int32_t>(3.0f * sinf(static_cast<float>(x) * 0.05f) +
                                                        2.0f * sinf(static_cast<float>(x) * 0.17f + 2.0f));
    if (top >= bottom) {
      continue;
    }
    canvas_.drawFastVLine(x, top, bottom - top + 1, body[(x / 7) % 3]);
  }
  // Individual leaves scattered over the heap, thickest along the top edge.
  uint32_t seed = 0x1234567u;
  auto rnd = [&seed]() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed >> 4;
  };
  const int32_t heapH = h - baseTop;
  for (int i = 0; i < 90; ++i) {
    const int32_t x = static_cast<int32_t>(rnd() % static_cast<uint32_t>(w));
    const float dx = static_cast<float>(x) - cxf;
    const float inside = rad * rad - dx * dx;
    if (inside <= 0.0f) continue;
    const int32_t bottom = static_cast<int32_t>(cyf + sqrtf(inside));
    int32_t y = baseTop - 2 + static_cast<int32_t>(rnd() % static_cast<uint32_t>(heapH + 3));
    if (y > bottom - 2) continue;
    canvas_.fillEllipse(x, y, 5, 2, leaves[rnd() % 4]);
  }
}
