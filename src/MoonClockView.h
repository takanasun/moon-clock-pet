#pragma once

#include <Arduino.h>
#include <M5Unified.h>

// Full-screen moon dial clock for the StopWatch (round display).
//  - Moon: lit portion follows the real lunar phase (computed from UTC).
//  - Time, date and battery shown on the screen.
//  - Night (18:00-05:00): dark sky with stars; star count falls as the moon
//    fills (many at new moon, few at full). Winter nights add northern
//    hemisphere winter constellations.
//  - Day: bright sky with a seasonal tree (spring sakura, summer green,
//    autumn red, winter bare) when sunny.
//  - A pixel-art Claude Code character hops on the moon's surface.
//
// While active, FaceController should be disabled (see setMoonClockMode in
// main.cpp) so the face does not paint over it.
class MoonClockView {
public:
  void setActive(bool active, unsigned long now);
  bool active() const { return active_; }

  // Weather input. Only sunny is drawn as a tree; anything else draws clouds.
  void setSunny(bool sunny) { sunny_ = sunny; }

  // Interaction: a tap makes Clawd jump for joy, a shake makes the eyes spin.
  void triggerCheer(unsigned long now) { cheerStartMs_ = now; cheerUntilMs_ = now + 1800; }
  void triggerDizzy(unsigned long now) { dizzyUntilMs_ = now + 2500; }

  // Call at a steady cadence while active; internally rate-limited.
  // unixUtc is the current UTC epoch seconds; timeValid=false shows "--:--".
  // batteryLevel is 0-100, or negative when unknown.
  void update(unsigned long now, uint32_t unixUtc, bool timeValid,
              int batteryLevel, bool charging);

  // Double tap: sweets rain from the sky and Clawd eats them.
  void triggerSweets(unsigned long now);

  // ---- Care (Tamagotchi-style) ------------------------------------------------
  // Clawd gets hungry at 7:00, 12:00 and 18:00, poops after eating and can get
  // sick; the mood (shown as body colour: pink = happy, black = grumpy) follows
  // how well he is looked after. Call careTick from the main loop.
  void careTick(unsigned long now, uint32_t unixUtc, bool timeValid);
  // Tap on the clock page: true if it hit a care button (feed / medicine / toilet).
  bool clockTap(int32_t x, int32_t y, unsigned long now);
  bool careButtonAt(int32_t x, int32_t y) const;
  // Persistence of the care state (the caller stores it when takeCareDirty()).
  float mood() const { return mood_; }
  bool careHungry() const { return hungry_; }
  int carePoop() const { return poopCount_; }
  bool careSick() const { return sick_; }
  int32_t careMealKey() const { return lastMealKey_; }
  bool carePoopPending() const { return poopDueMs_ != 0; }
  uint32_t lastSweetUnix() const { return lastSweetUnix_; }
  void setCare(float mood, bool hungry, int poop, bool sick, int32_t mealKey, bool poopPending,
               uint32_t lastSweetUnix, unsigned long now) {
    lastSweetUnix_ = lastSweetUnix;
    mood_ = mood < 0.0f ? 0.0f : (mood > 100.0f ? 100.0f : mood);
    hungry_ = hungry;
    hungryMs_ = now;
    poopCount_ = static_cast<uint8_t>(poop < 0 ? 0 : (poop > 3 ? 3 : poop));
    poopMs_ = now;
    sick_ = sick;
    sickGraceMs_ = now;
    lastMealKey_ = mealKey;
    poopDueMs_ = poopPending ? now + 300000UL : 0;
  }
  bool takeCareDirty() { const bool d = careDirty_; careDirty_ = false; return d; }
  // Test helper (settings page): each call makes Clawd hungry, then adds poop, then sick, then clears.
  void careTestStep(unsigned long now);
  // Pet evolution: every 3 days the average mood decides the next form
  // (good care: a cute pet; <= 30: bat or mushroom; <= 15: skull cat or spiky).
  int petIndex() const { return petIdx_; }
  int32_t petPeriod() const { return petPeriod_; }
  float moodSum() const { return moodSum_; }
  float moodMinutes() const { return moodMin_; }
  void setPet(int idx, int32_t period, float moodSum, float moodMin) {
    petIdx_ = static_cast<uint8_t>(idx < 0 || idx > 31 ? 0 : idx);
    petPeriod_ = period;
    moodSum_ = moodSum;
    moodMin_ = moodMin;
  }
  // Evolution egg: before the form changes the pet turns into an egg at bedtime;
  // touching it the next day makes it hatch in a puff of smoke.
  // Data for the phone-browser pet page.
  struct PetSprite {
    const uint8_t* idx;    // palette index image (null for Clawd)
    const uint16_t* pal;   // palette (index 0 = transparent)
    const uint16_t* rgb;   // plain RGB565 image (Clawd only, 0xFFFF = transparent)
    int w, h;
  };
  bool petSprite(int id, PetSprite& out) const;
  static constexpr int kMoodHistSize = 336;  // 7 days at one sample per 30 minutes
  const uint8_t* moodHistRaw() const { return moodHist_; }
  int moodHistHead() const { return moodHistHead_; }
  int moodHistCount() const { return moodHistCount_; }
  uint32_t moodHistLastUnix() const { return moodHistLastUnix_; }
  void setMoodHistory(const uint8_t* data, int head, int count, uint32_t lastUnix) {
    for (int i = 0; i < kMoodHistSize; ++i) moodHist_[i] = data != nullptr ? data[i] : 255;
    moodHistHead_ = head < 0 || head >= kMoodHistSize ? 0 : head;
    moodHistCount_ = count < 0 || count > kMoodHistSize ? 0 : count;
    moodHistLastUnix_ = lastUnix;
  }
  // Seasonal events and the outing (souvenirs).
  uint16_t souvenirMask() const { return souvenirMask_; }
  int32_t eventDoneKey() const { return eventDoneKey_; }
  int32_t outingDayKey() const { return outingDayKey_; }
  uint8_t outingMask() const { return outingMask_; }
  void setEventOuting(int32_t eventDone, uint16_t souvenirs, int32_t outingDay, uint8_t outingMask) {
    eventDoneKey_ = eventDone;
    souvenirMask_ = souvenirs;
    outingDayKey_ = outingDay;
    outingMask_ = outingMask;
  }
  void eventTestStep(unsigned long now);
  // Daily step goal and the last 7 days (index 0 = six days ago ... 6 = today).
  uint32_t stepGoal() const { return goalSteps_; }
  int32_t goalDoneKey() const { return goalDoneKey_; }
  void setGoal(uint32_t goal, int32_t doneKey) {
    goalSteps_ = goal < 1000 ? 1000 : (goal > 30000 ? 30000 : goal);
    goalDoneKey_ = doneKey;
  }
  void setStepHistory(const uint32_t* steps7, uint8_t validMask, int todayWeekday) {
    for (int i = 0; i < 7; ++i) hist7_[i] = steps7[i];
    histValid_ = validMask;
    histTodayWd_ = static_cast<int8_t>(todayWeekday);
  }
  // Pet encyclopedia: bit i is set once pet i has been met.
  uint32_t dexSeen() const { return dexSeen_; }
  void setDexSeen(uint32_t mask) { dexSeen_ = mask; }
  bool egg() const { return egg_; }
  int nextPet() const { return nextPet_; }
  void setEgg(bool egg, int nextPet) {
    egg_ = egg;
    nextPet_ = static_cast<uint8_t>(nextPet < 0 || nextPet > 7 ? 0 : nextPet);
  }
  // Stroking Clawd with a finger raises the mood (a few points per burst, then
  // slowly refilling). Returns true while the touch belongs to the stroking,
  // so the caller must not treat it as a swipe or a tap.
  bool petTouch(int32_t x, int32_t y, bool wasPressed, bool isPressed, unsigned long now);
  // ---- Alarms (Sunday..Saturday: on/off and time) ----
  uint16_t alarmPacked(int day) const {
    const AlarmSlot& a = alarms_[day % 7];
    return static_cast<uint16_t>((a.on ? 0x8000 : 0) | (a.hour * 60 + a.minute));
  }
  void setAlarmPacked(int day, uint16_t v) {
    AlarmSlot& a = alarms_[day % 7];
    a.on = (v & 0x8000) != 0;
    const int m = (v & 0x7FFF) % 1440;
    a.hour = static_cast<uint8_t>(m / 60);
    a.minute = static_cast<uint8_t>(m % 60);
  }
  void setAlarmFromWeb(int day, uint16_t v) {
    setAlarmPacked(day, v);
    alarmDirty_ = true;
  }
  // Steps of the last 7 days (index 0 = six days ago); today's value comes from the step counter.
  uint32_t weekSteps(int i) const { return (histValid_ & (1u << i)) ? hist7_[i] : 0; }
  int weekTodayWeekday() const { return histTodayWd_; }
  bool takeAlarmDirty() { const bool d = alarmDirty_; alarmDirty_ = false; return d; }
  void alarmTick(unsigned long now, uint32_t unixUtc, bool timeValid);
  bool alarmRinging() const { return alarmRinging_; }
  bool takeAlarmAlert() { const bool a = alarmAlert_; alarmAlert_ = false; return a; }
  // True when the next beep of a ringing alarm is due (every ~2.8 s, up to 60 s).
  bool alarmBeepDue(unsigned long now);
  void dismissAlarm() {
    alarmRinging_ = false;
    alarmSnoozing_ = false;
    snoozeCount_ = 0;
  }
  // Snooze: ring again in 5 minutes.
  void snoozeAlarm(unsigned long now) {
    alarmRinging_ = false;
    alarmSnoozing_ = true;
    snoozeUntilMs_ = now + 300000UL;
    if (snoozeCount_ < 99) ++snoozeCount_;
  }
  // Touch on the ringing screen: 1 = snooze, 2 = stop, 0 = neither.
  int alarmOverlayTap(int32_t x, int32_t y) const;
  bool takeCareAlert() { const bool a = careAlert_; careAlert_ = false; return a; }
  // Today's step count; 300 steps burn 100 kcal of Clawd's eaten calories.
  void setSteps(uint32_t steps, bool valid);
  // Calories eaten and not yet burned (drives how round Clawd looks). Saved by
  // the caller: bodyDirty() says when a save is due.
  float excessKcal() const { return excessKcal_; }
  uint32_t lastSteps() const { return lastSteps_; }
  void setBody(float excessKcal, uint32_t lastSteps) {
    excessKcal_ = excessKcal < 0.0f ? 0.0f : excessKcal;
    lastSteps_ = lastSteps;
    stepsInit_ = true;
  }
  bool takeBodyDirty() {
    const bool d = bodyDirty_;
    bodyDirty_ = false;
    return d;
  }

  // Device acceleration in g (raw sensor axes) for the summer water simulation.
  void setImu(float ax, float ay, float az, bool valid) {
    imuAx_ = ax; imuAy_ = ay; imuAz_ = az; imuValid_ = valid;
  }

  // ---- Pages (swipe): Clock - Pomodoro - Stopwatch - Settings ----------------------
  enum class Page : uint8_t { Clock, Pomodoro, Alarm, Steps, Games, Dex, Settings };
  Page page() const { return page_; }
  // dir > 0: finger moved right (next page: Clock > Pomodoro > Stopwatch > Settings > Clock ...);
  // dir < 0: moved left (previous page).
  void swipe(int dir, unsigned long now);
  // Tap at screen coordinates while not on the clock page.
  void pageTap(int32_t x, int32_t y, unsigned long now);
  // Advances the Pomodoro timer even when the view is not drawn.
  void backgroundTick(unsigned long now);
  bool pomodoroRunning() const { return pomoRunning_; }
  // True while a timer is running: the screen should not be switched off.
  bool keepAwake() const { return pomoRunning_ || alarmRinging_; }
  // Pomodoro lengths in minutes (focus, short break, long break); editable by
  // tapping the time on the Pomodoro page. The caller saves them when dirty.
  void setPomodoroMinutes(uint8_t focus, uint8_t shortBreak, uint8_t longBreak) {
    pomoMin_[0] = focus < 1 ? 1 : (focus > 99 ? 99 : focus);
    pomoMin_[1] = shortBreak < 1 ? 1 : (shortBreak > 99 ? 99 : shortBreak);
    pomoMin_[2] = longBreak < 1 ? 1 : (longBreak > 99 ? 99 : longBreak);
    if (!pomoRunning_) pomoRemainMs_ = pomoDurationMs(pomoPhase_);
  }
  uint8_t pomodoroMinutes(int phase) const { return pomoMin_[phase % 3]; }
  bool takePomodoroDirty() { const bool d = pomoDirty_; pomoDirty_ = false; return d; }
  bool takePomodoroAlert() { const bool a = pomoAlert_; pomoAlert_ = false; return a; }

  // Set once when the Wi-Fi RECONNECT button on the settings page was tapped.
  bool takeWifiReconnect() { const bool r = wifiReconnectReq_; wifiReconnectReq_ = false; return r; }

  // Network status shown on the settings page (UTF-8 SSID line, IP line).
  void setNetworkInfo(const char* line1, const char* line2) {
    strncpy(netLine1_, line1, sizeof(netLine1_) - 1);
    netLine1_[sizeof(netLine1_) - 1] = '\0';
    strncpy(netLine2_, line2, sizeof(netLine2_) - 1);
    netLine2_[sizeof(netLine2_) - 1] = '\0';
  }

  // Clock-setting editor (opened by holding both buttons). The view draws it
  // instead of the clock; the caller feeds touch/buttons and collects the result.
  void beginTimeEdit(uint32_t unixUtc, bool timeValid, unsigned long now);
  bool timeEditing() const { return editing_; }
  void cancelTimeEdit() { editing_ = false; }
  void timeEditTouch(int32_t x, int32_t y, bool wasPressed, bool isPressed, unsigned long now);
  void timeEditButton(bool increment, unsigned long now);  // false = next field
  // True once after OK was pressed; unixUtc receives the new time.
  bool takeTimeEditResult(uint32_t& unixUtc);

private:
  void drawTimeEdit(unsigned long now);
  void adjustEditField(int field, int delta);
  int editHitTest(int32_t x, int32_t y) const;
  void drawFrame(unsigned long now, uint32_t unixUtc, bool timeValid);
  float skyPhase_ = 3.0f;  // 0 day, 1 orange sunset/sunrise, 2 deep dusk, 3 night
  void drawSky(bool night, int season, float illum, unsigned long now);
  void drawClouds();
  void drawSeasonConstellations(int season, unsigned long now);
  void drawTree(int season);
  void drawBranch(int32_t x, int32_t y, float angle, float length, int depth, bool bloom);
  void drawBattery();
  void drawMoon(int32_t cx, int32_t cy, int32_t radius, float phaseAge, bool night);
  void renderMoonTexture(int32_t radius, float phase, bool night, uint8_t skyR, uint8_t skyG, uint8_t skyB);
  uint32_t moonSkyKey_ = 0xFFFFFFFFu;
  void drawCharacter(unsigned long now, int32_t x, int32_t groundY, float hopProgress,
                     bool facingLeft);
  void drawHeart(int32_t cx, int32_t cy, uint16_t color);
  void drawSnowPile(int percent, unsigned long now);
  void drawLeafPile(int percent);
  void drawPomodoroPage(unsigned long now);
  void drawAlarmPage(unsigned long now);
  void drawDexPage(unsigned long now);
  void drawEventDeco(unsigned long now, int event, int32_t gx, int32_t gy);
  void drawSouvenirIcon(int item, int32_t cx, int32_t cy, int32_t s);
  int eventShown() const { return eventOverride_ >= 0 ? eventOverride_ : eventToday_; }
  void drawStepsPage(unsigned long now);
  void drawGamesPage(unsigned long now);
  void gamesTap(int32_t x, int32_t y, unsigned long now);
  void awardGameMood(float points);
  void stepsTap(int32_t x, int32_t y, unsigned long now);
  void drawHero(unsigned long now, int hero, int32_t x, int32_t groundY, float lift,
                float hopProgress, bool facingLeft, bool cheer, bool dizzy);
  void dexTap(int32_t x, int32_t y, unsigned long now);
  void drawAlarmOverlay(unsigned long now);
  void drawSettingsPage(unsigned long now);
  void drawPageDots(int32_t y);
  void pomodoroTap(int32_t x, int32_t y, unsigned long now);
  void alarmTap(int32_t x, int32_t y, unsigned long now);
  void settingsTap(int32_t x, int32_t y, unsigned long now);
  void pomoComplete(unsigned long now);
  unsigned long pomoRemaining(unsigned long now) const;
  unsigned long pomoDurationMs(uint8_t phase) const { return static_cast<unsigned long>(pomoMin_[phase % 3]) * 60000UL; }
  void blitClawd(int32_t left, int32_t top, bool mirror);
  void drawExtras(bool night, unsigned long now);
  void drawOutfit(unsigned long now, int32_t left, int32_t top, float sw, float sh,
                  bool facingLeft, bool eyesFree);
  void updateWater(unsigned long now);
  void drawWater();
  void drawSweet(int type, int32_t x, int32_t y);
  void updateSweets(unsigned long now);
  void drawSweets(unsigned long now);
  void bodyScale(float& sw, float& sh, float& ratio) const;

  void drawCare(unsigned long now);
  void drawFlushWater(unsigned long now);
  int32_t flushFrontX(unsigned long now) const;
  void drawCareIcon(int kind, int32_t x, int32_t y);
  void drawCareButton(int kind, int32_t x, int32_t y, unsigned long now);
  void careButtonPos(int kind, int32_t& x, int32_t& y) const;
  void careMoodTint(uint16_t pixel, uint16_t& out) const;
  bool hungry_ = false;
  unsigned long hungryMs_ = 0;
  int32_t lastMealKey_ = -1;
  uint8_t poopCount_ = 0;
  unsigned long poopMs_ = 0;
  unsigned long poopDueMs_ = 0;
  bool sick_ = false;
  unsigned long sickGraceMs_ = 0;
  float mood_ = 50.0f;  // 0..100: <20 black, <40 purple, <60 orange (base), <80 yellow, else pink
  uint32_t lastSweetUnix_ = 0;  // when Clawd last ate a sweet (UTC)
  float sweetKcalToday_ = 0.0f;
  int32_t sweetDayKey_ = -1;
  bool careInit_ = false;
  unsigned long robotPhase_ = 0xFFFFFFFFUL;  // blue robot: flips robot <-> car every minute
  unsigned long robotPuffUntilMs_ = 0;
  bool petting_ = false;
  int32_t petLastX_ = 0;
  int32_t petLastY_ = 0;
  float petPath_ = 0.0f;
  float petBudget_ = 10.0f;
  unsigned long petBudgetMs_ = 0;
  int8_t petOverride_ = -1;   // settings-page test: show this pet instead of the real one
  bool sleepPreview_ = false;
  bool alarmSnoozing_ = false;
  unsigned long snoozeUntilMs_ = 0;
  uint8_t snoozeCount_ = 0;
  // Mini games (0 menu, 1 rock-paper-scissors + look-that-way, 2 timing jump).
  uint8_t gameMode_ = 0;
  uint8_t gPhase_ = 0;
  unsigned long gStateMs_ = 0;
  int8_t gUserHand_ = 0, gPetHand_ = 0, gJankenRes_ = 0;
  int8_t gUserDir_ = 0, gPetDir_ = 0;
  const char* gMsg_ = nullptr;
  uint8_t gJPhase_ = 0;
  int gJScore_ = 0, gJBest_ = 0;
  float gJObsX_ = 0.0f;
  bool gJObsScored_ = false;
  unsigned long gJLastMs_ = 0;
  float gJY_ = 0.0f, gJVy_ = 0.0f;  // jump height (px) and speed
  uint8_t gJJumps_ = 0;             // 0 on the ground, up to 2 (double jump)
  float liftOverride_ = -1.0f;      // game: draw the pet at exactly this height
  float gameBudget_ = 6.0f;
  unsigned long gameBudgetMs_ = 0;
  uint8_t moodHist_[kMoodHistSize] = {};
  int moodHistHead_ = 0;
  int moodHistCount_ = 0;
  uint32_t moodHistLastUnix_ = 0;
  unsigned long moodHistSampleMs_ = 0;
  int8_t eventOverride_ = -1;    // settings test
  int8_t eventToday_ = 0;
  uint8_t eventTestStep_ = 0;
  int32_t eventDoneKey_ = -1;
  unsigned long eventMsgUntilMs_ = 0;
  uint8_t outingPhase_ = 0;      // 0 home, 1 leaving, 2 away, 3 coming back
  unsigned long outingMs_ = 0;
  unsigned long outingAwayMs_ = 70000UL;
  bool outingTest_ = false;
  int32_t outingDayKey_ = -1;
  uint8_t outingMask_ = 0;
  uint16_t souvenirMask_ = 0;
  int8_t souvenirGot_ = -1;
  unsigned long souvenirMsgUntilMs_ = 0;
  int8_t svSel_ = 0;
  uint32_t goalSteps_ = 6000;
  int32_t goalDoneKey_ = -1;
  unsigned long goalMsgUntilMs_ = 0;
  uint32_t hist7_[7] = {0, 0, 0, 0, 0, 0, 0};
  uint8_t histValid_ = 0;
  int8_t histTodayWd_ = 0;
  uint32_t dexSeen_ = 0x01;
  int8_t dexSel_ = 0;
  uint8_t dexPage_ = 0;
  unsigned long heroIdleUntilMs_ = 0;  // random doze / thinking pose
  unsigned long heroNextIdleMs_ = 0;
  uint8_t heroIdleFrame_ = 0;
  bool egg_ = false;           // turned into an egg, waiting to hatch
  bool eggPreview_ = false;    // settings-page test
  bool eggReady_ = false;      // daytime: a touch may hatch it
  uint8_t nextPet_ = 0;        // the form it will hatch into
  unsigned long hatchMs_ = 0;  // hatching animation start (0 = none)
  uint8_t petTestStep_ = 0;
  uint8_t shownPet() const { return petOverride_ >= 0 ? static_cast<uint8_t>(petOverride_) : petIdx_; }
  bool sleeping_ = false;  // 01:00-06:00: Clawd sleeps under a blanket and does not hop
  uint8_t petIdx_ = 0;      // 0 = Clawd, 1.. = extra pets
  int32_t petPeriod_ = -1;  // 3-day period number the current pet was chosen for
  float moodSum_ = 0.0f;    // mood x minutes over the current period
  float moodMin_ = 0.0f;
  uint8_t careTestStep_ = 0;
  unsigned long moodFlashMs_ = 0;
  unsigned long careTestFlashMs_ = 0;
  bool wifiReconnectReq_ = false;
  unsigned long wifiFlashMs_ = 0;
  bool careDirty_ = false;
  unsigned long lastCareSaveMs_ = 0;
  unsigned long lastCareMs_ = 0;
  bool careAlert_ = false;
  unsigned long foodAnimMs_ = 0;
  unsigned long flushMs_ = 0;
  uint8_t flushPoop_ = 0;
  bool flushReset_ = true;
  unsigned long medMs_ = 0;

  M5Canvas canvas_;
  struct Sweet {
    bool active;
    uint8_t type;
    float x;
    float y;
    float vy;
    unsigned long spawnMs;
  };
  static constexpr int kMaxSweets = 8;
  Sweet sweets_[kMaxSweets] = {};
  unsigned long lastSweetMs_ = 0;
  float excessKcal_ = 0.0f;
  uint32_t lastSteps_ = 0;
  bool stepsInit_ = false;
  bool bodyDirty_ = false;
  unsigned long eatMs_ = 0;
  unsigned long popupMs_ = 0;
  int popupKcal_ = 0;
  int32_t charX_ = 0;        // last drawn sprite left (source space), for eating
  int32_t charTop_ = 0;
  int32_t charW_ = 64;
  int32_t charH_ = 45;
  float imuAx_ = 0.0f;
  float imuAy_ = 0.0f;
  float imuAz_ = 1.0f;
  bool imuValid_ = false;
  bool waterInit_ = false;
  float waterLevelFrac_ = 0.28f;  // surface distance from centre, as a fraction of the radius
  unsigned long lastWaterMs_ = 0;
  uint16_t outfit_ = 0;
  uint8_t extras_ = 0;
  bool skyGrey_ = false;
  int32_t bloomR_ = 6;
  uint16_t bloomColor_ = 0;
  uint32_t todaySteps_ = 0;
  bool stepsValid_ = false;
  unsigned long resetFlashMs_ = 0;
  Page page_ = Page::Clock;
  char netLine1_[48] = "";
  char netLine2_[32] = "";
  struct AlarmSlot {
    bool on;
    uint8_t hour;
    uint8_t minute;
  };
  AlarmSlot alarms_[7] = {{false, 7, 0}, {false, 7, 0}, {false, 7, 0}, {false, 7, 0},
                          {false, 7, 0}, {false, 7, 0}, {false, 7, 0}};  // Sun..Sat
  int alarmEditDay_ = -1;
  bool alarmRinging_ = false;
  bool alarmAlert_ = false;
  bool alarmDirty_ = false;
  unsigned long alarmRingStartMs_ = 0;
  unsigned long alarmLastBeepMs_ = 0;
  int32_t lastAlarmKey_ = -1;
  uint8_t alarmRingDay_ = 0;
  int32_t moonTopY_ = 0;
  uint32_t lastUnix_ = 0;
  bool lastUnixValid_ = false;
  uint8_t pomoPhase_ = 0;  // 0 focus, 1 short break, 2 long break
  bool pomoRunning_ = false;
  bool pomoAlert_ = false;
  unsigned long pomoEndMs_ = 0;
  unsigned long pomoRemainMs_ = 25UL * 60UL * 1000UL;
  uint8_t pomoDone_ = 0;
  uint8_t pomoMin_[3] = {25, 5, 15};
  bool pomoEditing_ = false;
  bool pomoDirty_ = false;
  unsigned long pomoFlashMs_ = 0;
  float waterTheta_ = 1.5708f;
  float waterOmega_ = 0.0f;
  float prevGx_ = 0.0f;
  float prevGy_ = 1.0f;
  bool editing_ = false;
  int editField_ = 3;
  int editValue_[5] = {2026, 1, 1, 12, 0};  // Y M D h m (local time)
  bool editDone_ = false;
  uint32_t editResult_ = 0;
  unsigned long editActivityMs_ = 0;
  int editPressTarget_ = -1;
  unsigned long editPressMs_ = 0;
  unsigned long editRepeatMs_ = 0;
  M5Canvas moonSprite_;
  bool moonSpriteReady_ = false;
  int32_t moonKey_ = -1;
  bool moonNight_ = true;
  unsigned long cheerStartMs_ = 0;
  unsigned long cheerUntilMs_ = 0;
  unsigned long dizzyUntilMs_ = 0;
  bool canvasReady_ = false;
  bool active_ = false;
  bool sunny_ = true;
  int batteryLevel_ = -1;
  bool batteryCharging_ = false;
  unsigned long lastFrameMs_ = 0;
  unsigned long hopStartMs_ = 0;
  bool hopMovingLeft_ = false;
  int32_t hopFromX_ = 0;
  int32_t hopToX_ = 0;
};
