#pragma once
// ============================================================
//  펫 규칙 (하드웨어와 무관한 순수 로직 — PC에서도 컴파일됨)
//  시간 단위는 전부 "초". 숫자는 아래 표(pet.cpp)에서 조절.
// ============================================================
#include <stdint.h>
#include <stddef.h>

enum Stage : uint8_t { ST_EGG, ST_BABY, ST_CHILD, ST_TEEN, ST_ADULT, ST_DEAD };

enum CharId : uint8_t {
  CH_EGG,        // 알
  CH_BABY,       // 콩이 (아기)
  CH_CHILD,      // 새싹이 (어린이)
  CH_TEEN_GOOD,  // 동글이 (청소년, 잘 돌봄)
  CH_TEEN_BAD,   // 삐죽이 (청소년, 돌봄 실수 많음)
  CH_ADULT_A,    // 반짝이 (성체, 최고)
  CH_ADULT_B,    // 둥실이 (성체, 보통)
  CH_ADULT_C,    // 투덜이 (성체, 아쉬움)
  CH_ADULT_S,    // 왕관이 (비밀 성체)
  CH_COUNT
};

enum Death : uint8_t { DEATH_NONE, DEATH_OLD, DEATH_HUNGER, DEATH_SICK };

// tick()이 돌려주는 사건 비트
enum : uint16_t {
  EV_CALL    = 1 << 0,   // 호출 시작 (삐삐삐)
  EV_HATCH   = 1 << 1,
  EV_EVOLVE  = 1 << 2,
  EV_DIE     = 1 << 3,
  EV_POOP    = 1 << 4,
  EV_SICK    = 1 << 5,
  EV_SLEEP   = 1 << 6,
  EV_WAKE    = 1 << 7,
  EV_AGE     = 1 << 8,
  EV_MISTAKE = 1 << 9,
};

enum ActResult : uint8_t {
  ACT_OK, ACT_REFUSE, ACT_SLEEPING, ACT_NOT_NEEDED,
  ACT_CURED, ACT_DOSE, ACT_SCOLD_OK, ACT_SCOLD_NO_REASON, ACT_INVALID
};

#define PET_MAGIC   0x54414D41u  // 'TAMA'
#define PET_VERSION 2

// 저장되는 상태 전체 (NVS에 통째로 저장)
struct PetState {
  uint32_t magic;
  uint16_t version;
  uint8_t  stage, ch;
  uint8_t  hunger, happy;        // 0~4 하트
  uint8_t  discipline;           // 0~100 (25 단위)
  uint8_t  weight;
  uint8_t  poops;                // 0~4
  uint8_t  sick;                 // 남은 약 횟수 (0 = 건강)
  uint8_t  sleeping, lightsOn;
  uint8_t  mistakes;             // 이번 단계 돌봄 실수
  uint8_t  discMiss;             // 이번 단계 훈육 놓침
  uint8_t  totalMistakes;
  uint8_t  death;
  uint16_t ageDays;
  uint32_t ageTime, stageTime;
  uint32_t hungerTimer, happyTimer, poopTimer, nextPoop, whimTimer, nextWhim;
  uint32_t hungerCall, happyCall, lightCall, whimCall;   // 남은 호출 시간 (0 = 없음)
  uint32_t dirtyTime, starveTime, sickTime;
  uint32_t hungerIdle, happyIdle;   // 0하트로 방치된 시간 → 1시간마다 다시 호출
  uint32_t rng;
  // ---- v2에서 추가 (v1 저장 데이터는 여기 앞까지만 있음) ----
  uint8_t  skillWins;            // 이번 단계에서 실력 게임(JUMP/STOP) 이긴 횟수
  uint8_t  reserved[3];
  uint32_t fatTimer;             // 과체중으로 지낸 시간
};
#define PET_V1_SIZE offsetof(PetState, skillWins)

struct CharInfo {
  uint16_t hungerMin, happyMin, poopMin;  // 하트 1개 줄어드는 주기, 똥 주기 (분)
  uint8_t  baseWeight;
  uint8_t  bedHour, wakeHour;             // 잠자는 시각 (255 = 안 잠)
  uint8_t  lifeDays;                      // 성체 수명 (일)
};

class Pet {
public:
  PetState s;

  void newEgg(uint32_t seed);
  uint16_t tick(uint32_t dt, uint8_t hour);   // dt초 경과, hour = 현재 시(0~23)

  ActResult feedMeal();
  ActResult feedSnack();
  ActResult canPlay();
  void      gameResult(bool win, bool skill);
  ActResult giveMedicine();
  ActResult flush();
  ActResult scold();
  void      setLights(bool on);

  bool alive() const   { return s.stage != ST_DEAD; }
  bool hatched() const { return s.stage != ST_EGG && s.stage != ST_DEAD; }
  bool callActive() const { return s.hungerCall || s.happyCall || s.lightCall || s.whimCall; }
  bool isFat() const;
  const CharInfo& info() const;
  uint32_t rnd();

private:
  uint16_t ev;
  void evolve(uint8_t newCh);
  void die(uint8_t cause);
  void decHunger();
  void decHappy();
  bool isNight(uint8_t hour) const;
  uint32_t randRange(uint32_t lo, uint32_t hi);
};
