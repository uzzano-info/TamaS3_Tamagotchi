#include "pet.h"
#include <string.h>

// ============================================================
//  밸런스 표 — 숫자를 바꿔서 난이도를 조절하세요
// ============================================================
static const CharInfo CHAR_INFO[CH_COUNT] = {
  //  배고픔  행복   똥   몸무게  잠   기상  수명(일)
  {    0,     0,    0,     5,  255, 255,   0 },  // 알
  {    4,     5,   10,     5,  255, 255,   0 },  // 콩이   (아기는 1시간 동안 손이 많이 감)
  {   45,    50,   80,    10,   20,   9,   0 },  // 새싹이
  {   70,    80,  110,    20,   21,   9,   0 },  // 동글이
  {   55,    60,  100,    22,   21,   9,   0 },  // 삐죽이
  {  100,   110,  130,    30,   22,   9,  12 },  // 반짝이
  {   80,    85,  120,    35,   22,   9,   9 },  // 둥실이
  {   60,    60,  100,    40,   23,  10,   6 },  // 투덜이
  {  120,   130,  140,    28,   22,   9,  15 },  // 왕관이 (비밀)
};

static const uint32_t EGG_SEC      = 90;            // 알이 깨는 시간
static const uint32_t BABY_SEC     = 60UL * 60;     // 아기 1시간
static const uint32_t CHILD_SEC    = 24UL * 3600;   // 어린이 1일
static const uint32_t TEEN_SEC     = 48UL * 3600;   // 청소년 2일
static const uint32_t CALL_SEC     = 15UL * 60;     // 호출 후 15분 안에 안 돌보면 돌봄 실수
static const uint32_t RECALL_SEC   = 60UL * 60;     // 하트 0인 채로 두면 1시간마다 다시 호출
static const uint32_t STARVE_SEC   = 12UL * 3600;   // 배고픔 0으로 12시간(깨어 있는 시간 기준) → 죽음
static const uint32_t SICK_DIE_SEC = 12UL * 3600;   // 아픈 채로 12시간 → 죽음
static const uint32_t DIRTY_LIMIT  = 6UL * 3600;    // 똥 1개면 6시간, 4개면 1.5시간 뒤 병
static const uint32_t WHIM_MIN     = 120UL * 60;    // 떼쓰기(훈육 기회) 간격 2~4시간
static const uint32_t WHIM_MAX     = 240UL * 60;
static const uint8_t  FAT_OVER     = 15;            // 기본 몸무게보다 15 이상 무거우면 과체중
static const uint32_t FAT_CHECK    = 2UL * 3600;    // 과체중이면 2시간마다 1/3 확률로 병
static const uint8_t  SECRET_WINS  = 5;             // 비밀 진화: 청소년 때 실력 게임 5승 + 실수 0 + 훈육 100
// ============================================================

static inline uint32_t minU(uint32_t a, uint32_t b) { return a < b ? a : b; }

const CharInfo& Pet::info() const { return CHAR_INFO[s.ch < CH_COUNT ? s.ch : 0]; }

uint32_t Pet::rnd() {
  uint32_t x = s.rng ? s.rng : 0x9E3779B9u;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  s.rng = x;
  return x;
}

uint32_t Pet::randRange(uint32_t lo, uint32_t hi) {
  if (hi <= lo) return lo;
  return lo + rnd() % (hi - lo + 1);
}

void Pet::newEgg(uint32_t seed) {
  memset(&s, 0, sizeof(s));
  s.magic = PET_MAGIC;
  s.version = PET_VERSION;
  s.stage = ST_EGG;
  s.ch = CH_EGG;
  s.lightsOn = 1;
  s.rng = seed ? seed : 12345;
  s.weight = CHAR_INFO[CH_EGG].baseWeight;
}

bool Pet::isNight(uint8_t hour) const {
  const CharInfo& ci = info();
  if (ci.bedHour > 23) return false;
  if (ci.bedHour > ci.wakeHour) return hour >= ci.bedHour || hour < ci.wakeHour;
  return hour >= ci.bedHour && hour < ci.wakeHour;
}

bool Pet::isFat() const {
  return hatched() && s.weight >= info().baseWeight + FAT_OVER;
}

void Pet::decHunger() {
  if (s.hunger == 0) return;
  s.hunger--;
  if (s.weight > info().baseWeight) s.weight--;    // 소화: 밥(+1)은 배고파지면서 다시 빠짐 → 살찌는 건 간식 탓
  if (s.hunger == 0) { s.hungerCall = CALL_SEC; ev |= EV_CALL; }
}

void Pet::decHappy() {
  if (s.happy == 0) return;
  s.happy--;
  if (s.happy == 0) { s.happyCall = CALL_SEC; ev |= EV_CALL; }
}

void Pet::evolve(uint8_t newCh) {
  s.stage++;
  s.ch = newCh;
  s.stageTime = 0;
  s.mistakes = 0;
  s.discMiss = 0;
  s.weight = info().baseWeight;
  s.hungerTimer = s.happyTimer = 0;
  s.poopTimer = 0;
  s.nextPoop = info().poopMin * 60UL;
  s.whimTimer = 0;
  s.nextWhim = randRange(WHIM_MIN, WHIM_MAX);
  s.skillWins = 0;
  s.fatTimer = 0;
  ev |= EV_EVOLVE;
}

void Pet::die(uint8_t cause) {
  s.stage = ST_DEAD;
  s.death = cause;
  s.sleeping = 0;
  s.lightsOn = 1;
  s.hungerCall = s.happyCall = s.lightCall = s.whimCall = 0;
  ev |= EV_DIE;
}

// 호출 카운트다운. 만료되면 true
static bool countdown(uint32_t& call, uint32_t dt) {
  if (!call) return false;
  if (dt >= call) { call = 0; return true; }
  call -= dt;
  return false;
}

uint16_t Pet::tick(uint32_t dt, uint8_t hour) {
  ev = 0;
  if (s.stage == ST_DEAD || dt == 0) return 0;

  // ---- 알 ----
  if (s.stage == ST_EGG) {
    s.stageTime += dt;
    if (s.stageTime >= EGG_SEC) {
      s.stage = ST_BABY;
      s.ch = CH_BABY;
      s.stageTime = 0;
      s.hunger = 2;
      s.happy = 2;
      s.weight = info().baseWeight;
      s.nextPoop = info().poopMin * 60UL;
      ev |= EV_HATCH;
    }
    return ev;
  }

  // ---- 잠 ----
  bool night = isNight(hour);
  if (night && !s.sleeping) {
    s.sleeping = 1;
    s.hungerCall = s.happyCall = s.whimCall = 0;   // 잠들면 다른 호출은 취소 (실수 아님)
    if (s.lightsOn) { s.lightCall = CALL_SEC; ev |= EV_CALL; }
    ev |= EV_SLEEP;
  } else if (!night && s.sleeping) {
    s.sleeping = 0;
    s.lightsOn = 1;
    s.lightCall = 0;
    ev |= EV_WAKE;
  }

  // ---- 호출 만료 → 돌봄 실수 ----
  if (countdown(s.hungerCall, dt) && s.hunger == 0) { s.mistakes++; s.totalMistakes++; ev |= EV_MISTAKE; }
  if (countdown(s.happyCall, dt) && s.happy == 0)   { s.mistakes++; s.totalMistakes++; ev |= EV_MISTAKE; }
  if (countdown(s.lightCall, dt) && s.lightsOn && s.sleeping) { s.mistakes++; s.totalMistakes++; ev |= EV_MISTAKE; }
  if (countdown(s.whimCall, dt)) { s.discMiss++; }

  // ---- 나이 ----
  s.ageTime += dt;
  while (s.ageTime >= 86400UL) { s.ageTime -= 86400UL; s.ageDays++; ev |= EV_AGE; }
  s.stageTime += dt;

  const CharInfo& ci = info();

  // ---- 깨어 있을 때만: 배고픔·행복 감소, 똥, 떼쓰기 ----
  if (!s.sleeping) {
    uint32_t hp = ci.hungerMin * 60UL;
    s.hungerTimer += dt;
    while (s.hungerTimer >= hp) { s.hungerTimer -= hp; decHunger(); }

    uint32_t pp = ci.happyMin * 60UL;
    if (s.sick) pp /= 2;                         // 아프면 기분이 두 배 빨리 떨어짐
    s.happyTimer += dt;
    while (s.happyTimer >= pp) { s.happyTimer -= pp; decHappy(); }

    if (!s.nextPoop) s.nextPoop = ci.poopMin * 60UL;
    s.poopTimer += dt;
    while (s.poopTimer >= s.nextPoop) {
      s.poopTimer -= s.nextPoop;
      if (s.poops < 4) { s.poops++; ev |= EV_POOP; }
      uint32_t base = ci.poopMin * 60UL;
      s.nextPoop = randRange(base, base + base / 2);
    }

    if ((s.stage == ST_CHILD || s.stage == ST_TEEN) && !s.whimCall) {
      if (!s.nextWhim) s.nextWhim = randRange(WHIM_MIN, WHIM_MAX);
      s.whimTimer += dt;
      if (s.whimTimer >= s.nextWhim) {
        s.whimTimer = 0;
        s.nextWhim = randRange(WHIM_MIN, WHIM_MAX);
        if (s.hunger > 0 && s.happy > 0 && !s.sick) { s.whimCall = CALL_SEC; ev |= EV_CALL; }
      }
    }

    if (s.hunger == 0) s.starveTime += dt; else s.starveTime = 0;
    if (s.sick) s.sickTime += dt;

    // 0하트로 계속 방치하면 다시 호출 (또 놓치면 또 실수)
    if (s.hunger == 0 && !s.hungerCall) {
      s.hungerIdle += dt;
      if (s.hungerIdle >= RECALL_SEC) { s.hungerIdle = 0; s.hungerCall = CALL_SEC; ev |= EV_CALL; }
    } else s.hungerIdle = 0;
    if (s.happy == 0 && !s.happyCall) {
      s.happyIdle += dt;
      if (s.happyIdle >= RECALL_SEC) { s.happyIdle = 0; s.happyCall = CALL_SEC; ev |= EV_CALL; }
    } else s.happyIdle = 0;

    // 과체중이면 가끔 병에 걸림 (간식만 주면 위험)
    if (isFat()) {
      s.fatTimer += dt;
      while (s.fatTimer >= FAT_CHECK) {
        s.fatTimer -= FAT_CHECK;
        if (!s.sick && rnd() % 3 == 0) { s.sick = 2; s.sickTime = 0; ev |= EV_SICK; }
      }
    } else s.fatTimer = 0;
  }

  // ---- 똥 방치 → 병 ----
  if (s.poops) {
    s.dirtyTime += dt * s.poops;
    if (!s.sick && s.dirtyTime >= DIRTY_LIMIT) {
      s.sick = 2;
      s.sickTime = 0;
      s.dirtyTime = 0;
      ev |= EV_SICK;
    }
  }

  // ---- 죽음 ----
  if (s.starveTime >= STARVE_SEC) { die(DEATH_HUNGER); return ev; }
  if (s.sickTime >= SICK_DIE_SEC) { die(DEATH_SICK); return ev; }
  if (s.stage == ST_ADULT && ci.lifeDays && s.stageTime >= ci.lifeDays * 86400UL && !s.sleeping) {
    die(DEATH_OLD);
    return ev;
  }

  // ---- 진화 (자는 중이면 아침까지 미룸) ----
  if (!s.sleeping) {
    if (s.stage == ST_BABY && s.stageTime >= BABY_SEC) {
      evolve(CH_CHILD);
    } else if (s.stage == ST_CHILD && s.stageTime >= CHILD_SEC) {
      evolve(s.mistakes <= 2 ? CH_TEEN_GOOD : CH_TEEN_BAD);
    } else if (s.stage == ST_TEEN && s.stageTime >= TEEN_SEC) {
      uint8_t m = s.mistakes + s.discMiss / 2;    // 훈육 놓침 2번 = 돌봄 실수 1번
      bool wasGood = (s.ch == CH_TEEN_GOOD);
      if (wasGood && m == 0 && s.discipline >= 100 && s.skillWins >= SECRET_WINS) evolve(CH_ADULT_S);
      else if (m <= 2 && s.discipline >= 75 && (wasGood || m == 0)) evolve(CH_ADULT_A);
      else if (m <= 5) evolve(CH_ADULT_B);
      else evolve(CH_ADULT_C);
    }
  }
  return ev;
}

// ============================================================
//  돌보기
// ============================================================
ActResult Pet::feedMeal() {
  if (!hatched()) return ACT_INVALID;
  if (s.sleeping) return ACT_SLEEPING;
  if (s.whimCall || s.hunger >= 4) return ACT_REFUSE;
  s.hunger++;
  if (s.weight < 99) s.weight++;
  s.hungerCall = 0;
  s.starveTime = 0;
  return ACT_OK;
}

ActResult Pet::feedSnack() {
  if (!hatched()) return ACT_INVALID;
  if (s.sleeping) return ACT_SLEEPING;
  if (s.whimCall) return ACT_REFUSE;
  if (s.happy < 4) s.happy++;
  s.weight = (uint8_t)minU(99, s.weight + 2);
  s.happyCall = 0;
  return ACT_OK;
}

ActResult Pet::canPlay() {
  if (!hatched()) return ACT_INVALID;
  if (s.sleeping) return ACT_SLEEPING;
  if (s.whimCall || s.sick) return ACT_REFUSE;
  return ACT_OK;
}

void Pet::gameResult(bool win, bool skill) {
  if (win) {
    if (s.happy < 4) s.happy++;
    s.happyCall = 0;
    if (skill && s.skillWins < 255) s.skillWins++;
  }
  uint8_t loss = (win && skill) ? 2 : 1;           // 놀면 살이 빠짐 (실력 게임 이기면 더)
  for (uint8_t i = 0; i < loss; i++) if (s.weight > info().baseWeight) s.weight--;
}

ActResult Pet::giveMedicine() {
  if (!hatched()) return ACT_INVALID;
  if (!s.sick) return ACT_NOT_NEEDED;
  s.sick--;
  if (s.sick == 0) { s.sickTime = 0; return ACT_CURED; }
  return ACT_DOSE;
}

ActResult Pet::flush() {
  if (!hatched()) return ACT_INVALID;
  s.poops = 0;
  s.dirtyTime = 0;
  return ACT_OK;
}

ActResult Pet::scold() {
  if (!hatched()) return ACT_INVALID;
  if (s.sleeping) return ACT_SLEEPING;
  if (!s.whimCall) return ACT_SCOLD_NO_REASON;
  s.whimCall = 0;
  s.discipline = (uint8_t)minU(100, s.discipline + 25);
  return ACT_SCOLD_OK;
}

void Pet::setLights(bool on) {
  s.lightsOn = on ? 1 : 0;
  if (!on) s.lightCall = 0;
}
