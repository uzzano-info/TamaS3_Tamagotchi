#pragma once
// ============================================================
//  화면·메뉴·애니메이션·소리·미니게임 (하드웨어와 무관 — PC에서도 컴파일됨)
//  .ino는 버튼 상태를 넣어주고, 화면 버퍼와 소리 주파수를 꺼내 쓰기만 합니다.
// ============================================================
#include <stdint.h>
#include "pet.h"

struct Sprite;

enum Btn : uint8_t { BTN_A = 0, BTN_B = 1, BTN_C = 2 };

enum Mode : uint8_t {
  M_MAIN, M_FEED, M_LIGHT, M_GAMESEL, M_GAME, M_STATUS, M_DEX,
  M_CLOCK, M_CLOCK_SET, M_RESET, M_ANIM
};

enum Anim : uint8_t {
  A_NONE, A_EAT_MEAL, A_EAT_SNACK, A_REFUSE, A_HAPPY, A_SAD, A_MEDICINE,
  A_FLUSH, A_SCOLD_OK, A_SCOLD_NO, A_HATCH, A_EVOLVE
};

enum GameType : uint8_t { G_GUESS, G_JUMP, G_STOP, G_COUNT };

struct Note { uint16_t freq, ms; };

class Game {
public:
  Pet pet;
  bool soundOn = true;
  uint32_t clock = 12UL * 3600;   // 현지 시각 (초). hour = (clock % 86400) / 3600
  bool clockSynced = false;       // 인터넷 시간으로 맞춘 시각인지
  uint32_t screenTimeoutMs = 120000;
  uint16_t speed = 1;

  // 펫이 바뀌어도 남는 기록 (.ino가 따로 저장)
  uint16_t dexMask = 0;           // 키워본 캐릭터 (비트 = CharId)
  uint16_t generation = 1;        // 몇 번째 알인지
  uint16_t jumpBest = 0;          // 점프 게임 최고 점수

  void begin(uint32_t nowMs, uint32_t seed);
  void setClock(uint32_t localSec, bool synced) { clock = localSec; clockSynced = synced; }
  void startClockSet() { mode = M_CLOCK_SET; }
  // 꺼져 있던 시간 따라잡기 (소리·애니메이션 없이 1분 단위로 진행)
  void catchUp(uint32_t fromClock, uint32_t seconds);

  void update(uint32_t nowMs, const bool btn[3]);
  void render(uint8_t* fb);            // 128x64, 1바이트=가로 8픽셀 (Adafruit drawBitmap 형식)
  uint16_t toneFreq() const { return curFreq; }
  bool takeSaveRequest() { bool r = saveReq; saveReq = false; return r; }
  bool screenAwake() const { return awake; }
  uint8_t hour() const { return (uint8_t)((clock % 86400UL) / 3600UL); }
  uint8_t dexCount() const;

private:
  // 시간
  uint32_t lastMs = 0, msAcc = 0;
  // 입력
  bool prev[3] = {false, false, false};
  uint32_t downAt[3] = {0, 0, 0};
  bool holdFired[3] = {false, false, false};
  bool ignore[3] = {false, false, false};   // 화면 깨우는 데 쓴 버튼 입력은 무시
  uint32_t comboAt = 0;
  bool comboFired = false, comboLock = false;
  uint32_t lastInputMs = 0;
  bool awake = true;
  uint32_t repeatAt = 0;
  // 화면 상태
  Mode mode = M_MAIN;
  Mode afterAnim = M_MAIN;
  int8_t sel = -1;          // 선택된 아이콘 (-1 = 없음)
  uint8_t cursor = 0;       // 하위 메뉴 커서
  uint8_t page = 0;         // 상태 화면 페이지
  uint8_t dexIdx = 1;       // 도감에서 보고 있는 캐릭터
  Anim anim = A_NONE;
  uint32_t animStart = 0, animLen = 0;
  uint8_t animOldCh = 0, animOldPoops = 0;
  bool chainHappy = false;
  // 산책
  int8_t petX = 10;
  uint32_t stepAt = 0, hopUntil = 0;
  uint8_t frame = 0;
  uint32_t nowMs_ = 0;
  // 미니게임 공통
  uint8_t gType = G_GUESS;
  uint8_t gRound = 0, gWins = 0, gPhase = 0, gGuess = 0, gDir = 0;
  uint32_t gPhaseAt = 0;
  bool gWin = false;
  // 점프 게임
  struct Obstacle { int8_t x; uint8_t kind; };   // kind 0 = 없음, 1 = 바위, 2 = 기둥
  Obstacle obs[4];
  uint32_t jTickAt = 0, jJumpAt = 0;
  uint16_t jTickMs = 75;
  bool jJumping = false;
  uint8_t jScore = 0, jScroll = 0, jGap = 16;
  bool jNewBest = false;
  // 타이밍 게임
  int8_t sMarker = 1, sDir = 1;
  uint8_t sHalf = 3, sTickMs = 45;
  uint32_t sTickAt = 0;
  bool sHit = false;
  // 소리
  const Note* snd = nullptr;
  uint8_t sndIdx = 0;
  uint32_t sndAt = 0;
  uint16_t curFreq = 0;
  bool saveReq = false;
  // 가상 LCD 32x16
  uint8_t lcd[16][32];

  void handleEvents(uint16_t ev);
  void onPress(uint8_t b);
  void onRelease(uint8_t b, bool wasHold);
  void onHold(uint8_t b);
  void runIcon(uint8_t icon);
  void startAnim(Anim a, uint32_t len, Mode next = M_MAIN);
  void play(const Note* n);
  void updateSound();
  void updateWalk();
  void resetPet();
  void unlock(uint8_t ch);
  // 미니게임
  void startGame(uint8_t type);
  void gamePress(uint8_t b);
  void updateGame();
  void finishGame(bool win, bool skill);
  int  jumpHeight() const;

  // 그리기
  void lcdClear();
  void lcdDot(int x, int y, bool on = true);
  void lcdSprite(const struct Sprite& s, int x, int y, bool flip = false, int cropRight = 0);
  void lcdText(int x, int y, const char* str);
  void lcdNumber(int xRight, int y, uint32_t v);
  void drawPetScene();
  void drawMenu2(const char* a, const char* b);
  void drawGameSel();
  void drawStatus();
  void drawDex();
  void drawClock();
  void drawGame();
  void drawAnim();
  void drawHearts(uint8_t n);
  const struct Sprite& petSprite(uint8_t ch, int frameIdx, bool sleepFace) const;
};
