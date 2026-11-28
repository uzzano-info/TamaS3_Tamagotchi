#include "game.h"
#include "sprites.h"
#include <string.h>
#include <stdio.h>

// ============================================================
//  소리 (주파수 Hz, 길이 ms). 주파수 0 = 쉼표, 길이 0 = 끝
// ============================================================
static const Note SND_KEY[]    = {{2700, 25}, {0, 0}};
static const Note SND_CALL[]   = {{2093, 110}, {0, 90}, {2093, 110}, {0, 90}, {2093, 110}, {0, 0}};
static const Note SND_OK[]     = {{1760, 70}, {2349, 110}, {0, 0}};
static const Note SND_NO[]     = {{440, 120}, {0, 40}, {330, 200}, {0, 0}};
static const Note SND_HAPPY[]  = {{1568, 90}, {2093, 90}, {2637, 160}, {0, 0}};
static const Note SND_SAD[]    = {{659, 180}, {523, 180}, {392, 320}, {0, 0}};
static const Note SND_EAT[]    = {{1200, 50}, {0, 250}, {1200, 50}, {0, 250}, {1200, 50}, {0, 0}};
static const Note SND_FLUSH[]  = {{1200, 40}, {1000, 40}, {800, 40}, {600, 40}, {500, 40}, {400, 90}, {0, 0}};
static const Note SND_SCOLD[]  = {{3000, 60}, {0, 40}, {3000, 180}, {0, 0}};
static const Note SND_HATCH[]  = {{1047, 100}, {1319, 100}, {1568, 100}, {2093, 240}, {0, 0}};
static const Note SND_EVOLVE[] = {{1568, 80}, {0, 30}, {1568, 80}, {0, 30}, {2093, 80}, {2637, 80}, {3136, 240}, {0, 0}};
static const Note SND_DIE[]    = {{784, 250}, {740, 250}, {698, 250}, {659, 600}, {0, 0}};
static const Note SND_JUMP[]   = {{1500, 30}, {2200, 40}, {0, 0}};
static const Note SND_POINT[]  = {{2637, 35}, {0, 0}};
static const Note SND_CRASH[]  = {{330, 120}, {0, 30}, {220, 260}, {0, 0}};
static const Note SND_HIT[]    = {{2093, 60}, {2637, 100}, {0, 0}};
static const Note SND_MISS[]   = {{440, 200}, {0, 0}};
static const Note SND_BEST[]   = {{1568, 80}, {2093, 80}, {2637, 80}, {3136, 80}, {2637, 80}, {3136, 260}, {0, 0}};

// 미니게임 설정
static const int      RUNNER_X  = 3;
static const uint32_t JUMP_MS   = 650;   // 점프 체공 시간
static const uint32_t JUMP_H    = 6;     // 점프 높이 (점)
static const uint8_t  JUMP_WIN  = 10;    // 10개 넘으면 승리
static const uint8_t  JUMP_GOAL = 20;    // 20개 넘으면 완주

static const uint32_t HOLD_MS  = 1500;   // 길게 누르기
static const uint32_t COMBO_MS = 3000;   // A+B+C 동시에 3초 → 새 알

// 가상 LCD → 실제 화면 배치
static const int LCD_X0 = 16, LCD_Y0 = 8, LCD_PITCH = 3, LCD_DOT = 2;

static inline int spriteW(const Sprite& s) { return (int)strlen(s.rows[0]); }
static inline int clampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ============================================================
//  시작 / 시간
// ============================================================
void Game::begin(uint32_t nowMs, uint32_t seed) {
  (void)seed;
  lastMs = nowMs;
  lastInputMs = nowMs;
  nowMs_ = nowMs;
  stepAt = nowMs;
  mode = M_MAIN;
  sel = -1;
  petX = 10;
  unlock(pet.s.ch);
}

void Game::unlock(uint8_t ch) {
  if (ch < 16 && !(dexMask & (1u << ch))) { dexMask |= (uint16_t)(1u << ch); saveReq = true; }
}

uint8_t Game::dexCount() const {
  uint8_t n = 0;
  for (uint8_t c = CH_BABY; c < CH_COUNT; c++) if (dexMask & (1u << c)) n++;
  return n;
}

void Game::catchUp(uint32_t fromClock, uint32_t seconds) {
  clock = fromClock;
  while (seconds && pet.alive()) {
    uint32_t dt = seconds > 60 ? 60 : seconds;
    uint16_t ev = pet.tick(dt, hour());
    if (ev & (EV_HATCH | EV_EVOLVE)) unlock(pet.s.ch);
    clock += dt;
    seconds -= dt;
  }
  clock += seconds;
  saveReq = true;
}

void Game::update(uint32_t nowMs, const bool btn[3]) {
  nowMs_ = nowMs;

  // ---- 게임 시간 진행 ----
  uint32_t d = nowMs - lastMs;
  lastMs = nowMs;
  if (d > 5000) d = 5000;
  msAcc += d * speed;
  uint32_t secs = msAcc / 1000;
  msAcc %= 1000;
  if (secs) {
    uint8_t chBefore = pet.s.ch;
    uint16_t ev = pet.tick(secs, hour());
    clock += secs;
    if (ev & EV_EVOLVE) animOldCh = chBefore;
    if (ev & (EV_HATCH | EV_EVOLVE)) unlock(pet.s.ch);
    if (ev) handleEvents(ev);
  }

  // ---- 버튼 ----
  bool any = btn[0] || btn[1] || btn[2];
  if (btn[0] && btn[1] && btn[2]) {
    if (!comboAt) comboAt = nowMs ? nowMs : 1;
    if (!comboFired && nowMs - comboAt >= COMBO_MS) {
      comboFired = comboLock = true;
      mode = M_RESET;
      anim = A_NONE;
      lastInputMs = nowMs;
      play(SND_OK);
    }
  } else {
    comboAt = 0;
    comboFired = false;
  }

  if (comboLock) {
    if (!any) comboLock = false;
    for (int b = 0; b < 3; b++) { prev[b] = btn[b]; ignore[b] = btn[b]; }
  } else {
    for (uint8_t b = 0; b < 3; b++) {
      if (btn[b] && !prev[b]) {                       // 누른 순간
        downAt[b] = nowMs;
        holdFired[b] = false;
        if (!awake) {                                 // 꺼진 화면은 깨우기만
          ignore[b] = true;
          lastInputMs = nowMs;
          awake = true;
        } else {
          ignore[b] = false;
          lastInputMs = nowMs;
          if (mode != M_ANIM) { play(SND_KEY); onPress(b); }
        }
      } else if (btn[b] && prev[b] && !holdFired[b] && nowMs - downAt[b] >= HOLD_MS) {
        holdFired[b] = true;
        if (!ignore[b]) onHold(b);
      } else if (!btn[b] && prev[b]) {                // 뗀 순간
        if (!ignore[b]) onRelease(b, holdFired[b]);
        ignore[b] = false;
      }
      prev[b] = btn[b];
    }
  }

  // 시계 맞추기: B를 누르고 있으면 분이 빠르게 올라감
  if (mode == M_CLOCK_SET && btn[BTN_B] && !ignore[BTN_B] && nowMs - downAt[BTN_B] > 600) {
    if ((int32_t)(nowMs - repeatAt) >= 0) {
      uint32_t day = clock / 86400UL, tod = clock % 86400UL;
      uint32_t h = tod / 3600, m = (tod / 60) % 60;
      clock = day * 86400UL + h * 3600UL + ((m + 1) % 60) * 60UL;
      repeatAt = nowMs + 120;
    }
  }

  // ---- 애니메이션 끝 ----
  if (mode == M_ANIM && nowMs - animStart >= animLen) {
    anim = A_NONE;
    mode = afterAnim;
    if (chainHappy) {
      chainHappy = false;
      play(SND_HAPPY);
      startAnim(A_HAPPY, 1600);
    }
  }

  if (mode == M_GAME) updateGame();
  updateWalk();
  updateSound();

  // ---- 화면 켜짐/꺼짐 ----
  bool keep = screenTimeoutMs == 0 || (nowMs - lastInputMs) < screenTimeoutMs ||
              pet.callActive() || mode == M_ANIM || mode == M_CLOCK_SET;
  if (awake && !keep) {
    awake = false;
    if (mode != M_RESET) mode = M_MAIN;
    sel = -1;
  } else if (keep) {
    awake = true;
  }
}

void Game::handleEvents(uint16_t ev) {
  bool lockMode = (mode == M_CLOCK_SET || mode == M_RESET);
  if (ev & (EV_CALL | EV_HATCH | EV_EVOLVE | EV_DIE | EV_SICK)) {
    lastInputMs = nowMs_;
    awake = true;
  }
  if (ev & (EV_HATCH | EV_EVOLVE | EV_DIE | EV_SICK | EV_MISTAKE | EV_SLEEP | EV_WAKE)) saveReq = true;

  if (ev & EV_DIE) {
    play(SND_DIE);
    if (!lockMode) { mode = M_MAIN; anim = A_NONE; sel = -1; }
    return;
  }
  if (ev & EV_HATCH) {
    play(SND_HATCH);
    animOldCh = CH_EGG;
    if (!lockMode) startAnim(A_HATCH, 1900);
    return;
  }
  if (ev & EV_EVOLVE) {
    play(SND_EVOLVE);
    if (!lockMode) startAnim(A_EVOLVE, 2200);
    return;
  }
  if (ev & EV_SLEEP) {
    if (mode == M_FEED || mode == M_GAME || mode == M_GAMESEL) mode = M_MAIN;
  }
  if (ev & EV_CALL) play(SND_CALL);
}

// ============================================================
//  입력
// ============================================================
void Game::onPress(uint8_t b) {
  switch (mode) {
    case M_MAIN:
      if (!pet.alive()) {
        if (b == BTN_B) mode = M_RESET;
        return;
      }
      if (b == BTN_A) sel = (int8_t)((sel + 1) % 7);
      else if (b == BTN_B) { if (sel < 0) mode = M_CLOCK; else runIcon((uint8_t)sel); }
      else sel = -1;
      return;

    case M_FEED:
      if (b == BTN_A) cursor ^= 1;
      else if (b == BTN_C) mode = M_MAIN;
      else {
        ActResult r = cursor == 0 ? pet.feedMeal() : pet.feedSnack();
        saveReq = true;
        if (r == ACT_OK) { play(SND_EAT); startAnim(cursor == 0 ? A_EAT_MEAL : A_EAT_SNACK, 2400); }
        else if (r == ACT_REFUSE) { play(SND_NO); startAnim(A_REFUSE, 1500); }
        else { play(SND_NO); mode = M_MAIN; }
      }
      return;

    case M_LIGHT:
      if (b == BTN_A) cursor ^= 1;
      else if (b == BTN_C) mode = M_MAIN;
      else { pet.setLights(cursor == 0); play(SND_OK); saveReq = true; mode = M_MAIN; }
      return;

    case M_GAMESEL:
      if (b == BTN_A) cursor = (uint8_t)((cursor + 1) % G_COUNT);
      else if (b == BTN_B) startGame(cursor);
      else mode = M_MAIN;
      return;

    case M_GAME:
      gamePress(b);
      return;

    case M_STATUS:
      if (b == BTN_C) { mode = M_MAIN; return; }
      if (page == 4 && b == BTN_B) { mode = M_DEX; dexIdx = CH_BABY; return; }   // 도감 열기
      if (++page > 4) mode = M_MAIN;
      return;

    case M_DEX:
      if (b == BTN_C) { mode = M_MAIN; return; }
      dexIdx = (uint8_t)(dexIdx + 1 >= CH_COUNT ? CH_BABY : dexIdx + 1);
      return;

    case M_CLOCK:
      if (b == BTN_A) { soundOn = !soundOn; saveReq = true; if (soundOn) play(SND_OK); }
      else if (b == BTN_B) mode = M_MAIN;
      return;   // C는 짧게 떼면 나가기, 길게 누르면 시계 맞추기

    case M_CLOCK_SET: {
      uint32_t day = clock / 86400UL, tod = clock % 86400UL;
      uint32_t h = tod / 3600, m = (tod / 60) % 60;
      if (b == BTN_A) h = (h + 1) % 24;
      else if (b == BTN_B) { m = (m + 1) % 60; repeatAt = nowMs_ + 600; }
      else { clockSynced = false; saveReq = true; play(SND_OK); mode = M_MAIN; return; }
      clock = day * 86400UL + h * 3600UL + m * 60UL;
      return;
    }

    case M_RESET:
      if (b == BTN_B) resetPet();
      else if (b == BTN_C) mode = M_MAIN;
      return;

    default:
      return;
  }
}

void Game::onRelease(uint8_t b, bool wasHold) {
  if (mode == M_CLOCK && b == BTN_C && !wasHold) mode = M_MAIN;
}

void Game::onHold(uint8_t b) {
  if (mode == M_CLOCK && b == BTN_C) { mode = M_CLOCK_SET; play(SND_OK); }
}

void Game::runIcon(uint8_t icon) {
  if (!pet.hatched()) { play(SND_NO); return; }
  ActResult r;
  switch (icon) {
    case 0:  // 밥
      if (pet.s.sleeping) { play(SND_NO); return; }
      mode = M_FEED; cursor = 0;
      return;
    case 1:  // 불
      mode = M_LIGHT; cursor = pet.s.lightsOn ? 0 : 1;
      return;
    case 2:  // 놀이
      r = pet.canPlay();
      if (r == ACT_OK) { mode = M_GAMESEL; cursor = 0; }
      else if (r == ACT_REFUSE) { play(SND_NO); startAnim(A_REFUSE, 1500); }
      else play(SND_NO);
      return;
    case 3:  // 약
      r = pet.giveMedicine();
      saveReq = true;
      if (r == ACT_NOT_NEEDED) { play(SND_NO); startAnim(A_REFUSE, 1500); }
      else if (r == ACT_DOSE || r == ACT_CURED) {
        play(SND_OK);
        chainHappy = (r == ACT_CURED);
        startAnim(A_MEDICINE, 1800);
      }
      return;
    case 4:  // 화장실
      animOldPoops = pet.s.poops;
      pet.flush();
      saveReq = true;
      play(SND_FLUSH);
      startAnim(A_FLUSH, 1600);
      return;
    case 5:  // 상태
      mode = M_STATUS; page = 0;
      return;
    case 6:  // 훈육
      r = pet.scold();
      saveReq = true;
      if (r == ACT_SCOLD_OK) { play(SND_SCOLD); startAnim(A_SCOLD_OK, 1600); }
      else if (r == ACT_SCOLD_NO_REASON) { play(SND_NO); startAnim(A_SCOLD_NO, 1200); }
      else play(SND_NO);
      return;
  }
}

void Game::startAnim(Anim a, uint32_t len, Mode next) {
  anim = a;
  animStart = nowMs_;
  animLen = len;
  afterAnim = next;
  mode = M_ANIM;
}

void Game::resetPet() {
  pet.newEgg(pet.rnd() ^ nowMs_);
  if (generation < 9999) generation++;
  unlock(CH_EGG);
  mode = M_MAIN;
  sel = -1;
  petX = 10;
  saveReq = true;
  play(SND_OK);
}

// ============================================================
//  미니게임
//   GUESS: 왼쪽/오른쪽 맞히기 5판 (운)        3판 이상 → 승리
//   JUMP : 장애물 뛰어넘기 (실력, 최고점 저장)  10개 이상 → 승리
//   STOP : 움직이는 막대를 가운데서 멈추기 (실력) 5번 중 3번 → 승리
//  이기면 기분 +1. 실력 게임 승리는 비밀 진화 조건에 들어감
// ============================================================
static int obsW(uint8_t k) { return k == 1 ? 3 : 2; }
static int obsH(uint8_t k) { return k == 1 ? 2 : 3; }

void Game::startGame(uint8_t type) {
  gType = type;
  mode = M_GAME;
  gPhase = 0;
  gPhaseAt = nowMs_;
  gRound = 0;
  gWins = 0;
  if (type == G_JUMP) {
    for (int i = 0; i < 4; i++) obs[i].kind = 0;
    jTickMs = 75;
    jTickAt = nowMs_ + 800;          // 준비 시간
    jJumping = false;
    jScore = 0;
    jScroll = 0;
    jGap = 4;
    jNewBest = false;
  } else if (type == G_STOP) {
    sMarker = 1; sDir = 1; sHalf = 3; sTickMs = 45; sTickAt = nowMs_; sHit = false;
  }
}

int Game::jumpHeight() const {
  if (!jJumping) return 0;
  uint32_t t = nowMs_ - jJumpAt;
  if (t >= JUMP_MS) return 0;
  return (int)((4UL * JUMP_H * t * (JUMP_MS - t)) / (JUMP_MS * JUMP_MS));
}

void Game::gamePress(uint8_t b) {
  if (b == BTN_C && gPhase == 0) { mode = M_MAIN; return; }   // 그만두기
  switch (gType) {
    case G_GUESS:
      if (gPhase != 0 || b == BTN_C) return;
      gGuess = (b == BTN_A) ? 0 : 1;          // A = 왼쪽, B = 오른쪽
      gDir = (uint8_t)(pet.rnd() & 1);
      if (gGuess == gDir) { gWins++; play(SND_OK); } else play(SND_NO);
      gPhase = 1;
      gPhaseAt = nowMs_;
      return;
    case G_JUMP:
      if (gPhase == 0 && !jJumping) { jJumping = true; jJumpAt = nowMs_; play(SND_JUMP); }
      return;
    case G_STOP: {
      if (gPhase != 0) return;
      sHit = sMarker >= 16 - sHalf && sMarker <= 15 + sHalf;
      if (sHit) { gWins++; play(SND_HIT); } else play(SND_MISS);
      gPhase = 1;
      gPhaseAt = nowMs_;
      return;
    }
  }
}

void Game::finishGame(bool win, bool skill) {
  pet.gameResult(win, skill);
  saveReq = true;
  if (win) { play(SND_HAPPY); startAnim(A_HAPPY, 1600); }
  else { play(SND_SAD); startAnim(A_SAD, 1600); }
}

void Game::updateGame() {
  uint32_t el = nowMs_ - gPhaseAt;
  switch (gType) {
    case G_GUESS:
      if (gPhase == 1 && el >= 1200) {
        gRound++;
        gPhase = (gRound >= 5) ? 2 : 0;
        gPhaseAt = nowMs_;
      } else if (gPhase == 2 && el >= 1800) finishGame(gWins >= 3, false);
      return;

    case G_JUMP:
      if (gPhase == 0) {
        if (jJumping && nowMs_ - jJumpAt >= JUMP_MS) jJumping = false;
        while ((int32_t)(nowMs_ - jTickAt) >= (int32_t)jTickMs && gPhase == 0) {
          jTickAt += jTickMs;
          jScroll++;
          int h = jumpHeight();
          for (int i = 0; i < 4; i++) {
            Obstacle& o = obs[i];
            if (!o.kind) continue;
            o.x--;
            int w = obsW(o.kind);
            if (o.x + w == RUNNER_X) {                       // 방금 뛰어넘음
              jScore++;
              play(SND_POINT);
              if (jTickMs > 45) jTickMs -= 2;                 // 점점 빨라짐
            }
            if (o.x + w < 0) { o.kind = 0; continue; }
            bool xHit = o.x <= RUNNER_X + 4 && o.x + w - 1 >= RUNNER_X;
            bool yHit = (14 - h) >= (15 - obsH(o.kind));
            if (xHit && yHit) { gPhase = 1; gWin = false; gPhaseAt = nowMs_; play(SND_CRASH); }
          }
          if (gPhase == 0 && jScore >= JUMP_GOAL) { gPhase = 1; gWin = true; gPhaseAt = nowMs_; }
          if (jGap) jGap--;
          else {
            for (int i = 0; i < 4; i++) if (!obs[i].kind) {
              obs[i].kind = (uint8_t)(1 + pet.rnd() % 2);
              obs[i].x = 32;
              break;
            }
            uint8_t airDots = (uint8_t)(JUMP_MS / jTickMs + 1);
            jGap = (uint8_t)(airDots + 4 + pet.rnd() % 9);
          }
        }
      } else if (gPhase == 1 && el >= 1200) {
        gPhase = 2;
        gPhaseAt = nowMs_;
        if (jScore > jumpBest) { jumpBest = jScore; jNewBest = true; saveReq = true; play(SND_BEST); }
      } else if (gPhase == 2 && el >= 2200) {
        finishGame(jScore >= JUMP_WIN, true);
      }
      return;

    case G_STOP:
      if (gPhase == 0) {
        while (nowMs_ - sTickAt >= sTickMs) {
          sTickAt += sTickMs;
          sMarker = (int8_t)(sMarker + sDir);
          if (sMarker >= 30) { sMarker = 30; sDir = -1; }
          if (sMarker <= 1) { sMarker = 1; sDir = 1; }
        }
      } else if (gPhase == 1 && el >= 800) {
        gRound++;
        if (gRound >= 5) { gPhase = 2; gPhaseAt = nowMs_; }
        else {
          gPhase = 0;
          sHalf = (uint8_t)(3 - gRound / 2);                  // 목표 칸이 점점 좁아짐
          sTickMs = (uint8_t)(45 - gRound * 4);              // 점점 빨라짐
          sMarker = 1; sDir = 1; sTickAt = nowMs_;
        }
      } else if (gPhase == 2 && el >= 1800) {
        finishGame(gWins >= 3, true);
      }
      return;
  }
}

void Game::updateWalk() {
  if (nowMs_ - stepAt < 700) return;
  stepAt = nowMs_;
  frame ^= 1;
  if (mode != M_MAIN || !pet.hatched() || pet.s.sleeping) return;
  if (pet.s.hunger == 0 || pet.s.happy == 0 || pet.s.sick) return;   // 기운 없으면 제자리
  if (pet.s.happy >= 3 && nowMs_ >= hopUntil && pet.rnd() % 25 == 0) hopUntil = nowMs_ + 1400;  // 신나서 깡충
  int w = spriteW(petSprite(pet.s.ch, 0, false));
  int maxX = (pet.s.poops ? 20 : 32) - w;
  if (maxX < 0) maxX = 0;
  int step = (int)(pet.rnd() % 5) - 2;
  petX = (int8_t)clampI(petX + step, 0, maxX);
}

// ============================================================
//  소리
// ============================================================
void Game::play(const Note* n) {
  if (!soundOn) { snd = nullptr; curFreq = 0; return; }
  snd = n;
  sndIdx = 0;
  sndAt = nowMs_;
  curFreq = n[0].freq;
}

void Game::updateSound() {
  while (snd) {
    const Note& nt = snd[sndIdx];
    if (nt.ms == 0) { snd = nullptr; break; }
    if (nowMs_ - sndAt >= nt.ms) { sndAt += nt.ms; sndIdx++; continue; }
    curFreq = nt.freq;
    return;
  }
  curFreq = 0;
}

// ============================================================
//  그리기 — 가상 LCD (32x16)
// ============================================================
void Game::lcdClear() { memset(lcd, 0, sizeof(lcd)); }

void Game::lcdDot(int x, int y, bool on) {
  if (x < 0 || x >= 32 || y < 0 || y >= 16) return;
  lcd[y][x] = on ? 1 : 0;
}

void Game::lcdSprite(const Sprite& s, int x, int y, bool flip, int cropRight) {
  int w = spriteW(s);
  for (int r = 0; r < s.h; r++)
    for (int c = 0; c < w - cropRight; c++)
      if (s.rows[r][c] == '#') lcdDot(x + (flip ? w - 1 - c : c), y + r);
}

void Game::lcdText(int x, int y, const char* str) {
  for (; *str; str++, x += 4) {
    const char* g = fontGlyph(*str);
    for (int r = 0; r < 5; r++)
      for (int c = 0; c < 3; c++)
        if (g[r * 3 + c] == '#') lcdDot(x + c, y + r);
  }
}

void Game::lcdNumber(int xRight, int y, uint32_t v) {
  char buf[12];
  snprintf(buf, sizeof(buf), "%lu", (unsigned long)v);
  int w = (int)strlen(buf) * 4 - 1;
  lcdText(xRight + 1 - w, y, buf);
}

const Sprite& Game::petSprite(uint8_t ch, int f, bool z) const {
  switch (ch) {
    case CH_BABY:      return z ? S_BABY_Z    : (f ? S_BABY_2    : S_BABY_1);
    case CH_CHILD:     return z ? S_CHILD_Z   : (f ? S_CHILD_2   : S_CHILD_1);
    case CH_TEEN_GOOD: return z ? S_TEEN_G_Z  : (f ? S_TEEN_G_2  : S_TEEN_G_1);
    case CH_TEEN_BAD:  return z ? S_TEEN_B_Z  : (f ? S_TEEN_B_2  : S_TEEN_B_1);
    case CH_ADULT_A:   return z ? S_ADULT_A_Z : (f ? S_ADULT_A_2 : S_ADULT_A_1);
    case CH_ADULT_B:   return z ? S_ADULT_B_Z : (f ? S_ADULT_B_2 : S_ADULT_B_1);
    case CH_ADULT_C:   return z ? S_ADULT_C_Z : (f ? S_ADULT_C_2 : S_ADULT_C_1);
    case CH_ADULT_S:   return z ? S_ADULT_S_Z : (f ? S_ADULT_S_2 : S_ADULT_S_1);
    default:           return S_EGG;
  }
}

static const int POOP_POS[4][2] = {{27, 12}, {21, 12}, {27, 7}, {21, 7}};

void Game::drawPetScene() {
  if (!pet.alive()) {                                   // 유령 + 비석
    int gy = 4 + frame;
    lcdSprite(S_HALO, 3, gy - 4);
    lcdSprite(S_GHOST, 2, gy);
    lcdSprite(S_TOMB, 22, 8);
    return;
  }
  if (pet.s.stage == ST_EGG) {
    lcdSprite(S_EGG, frame ? 11 : 9, 2);
    return;
  }
  if (!pet.s.lightsOn) {                                // 불 꺼짐: 깜깜, 자는 중이면 Z만
    if (pet.s.sleeping) {
      if (frame) lcdText(24, 4, "Z");
      lcdText(28, 0, "Z");
    }
    return;
  }
  const Sprite& sp = petSprite(pet.s.ch, frame, pet.s.sleeping);
  int w = spriteW(sp);
  if (pet.s.sleeping) {
    lcdSprite(sp, (32 - w) / 2 - 2, 16 - sp.h);
    if (frame) lcdText(24, 4, "Z");
    lcdText(28, 0, "Z");
  } else {
    int dy = (nowMs_ < hopUntil && sp.h <= 15 && ((nowMs_ / 175) & 1)) ? -1 : 0;
    lcdSprite(sp, petX, 16 - sp.h + dy);
  }
  for (int i = 0; i < pet.s.poops && i < 4; i++) lcdSprite(S_POOP, POOP_POS[i][0], POOP_POS[i][1]);
  if (pet.s.sick && frame) lcdSprite(S_SKULL, 0, 0);
}

void Game::drawMenu2(const char* a, const char* b) {
  char buf[12];
  snprintf(buf, sizeof(buf), "%s%s", cursor == 0 ? ">" : " ", a);
  lcdText(0, 2, buf);
  snprintf(buf, sizeof(buf), "%s%s", cursor == 1 ? ">" : " ", b);
  lcdText(0, 9, buf);
}

void Game::drawHearts(uint8_t n) {
  for (int i = 0; i < 4; i++) lcdSprite(i < n ? S_HEART_FULL : S_HEART_EMPTY, i * 8, 9);
}

void Game::drawStatus() {
  switch (page) {
    case 0:
      lcdText(1, 2, "AGE");  lcdNumber(30, 2, pet.s.ageDays);
      lcdText(1, 9, "WT");
      if (!pet.isFat() || frame) lcdNumber(30, 9, pet.s.weight);   // 과체중이면 깜빡임
      break;
    case 1: {
      lcdText(1, 2, "DISC");
      for (int x = 1; x <= 30; x++) { lcdDot(x, 9); lcdDot(x, 14); }
      for (int y = 9; y <= 14; y++) { lcdDot(1, y); lcdDot(30, y); }
      int fill = pet.s.discipline * 26 / 100;
      for (int x = 0; x < fill; x++) for (int y = 11; y <= 12; y++) lcdDot(3 + x, y);
      break;
    }
    case 2: lcdText(1, 1, "HUNGRY"); drawHearts(pet.s.hunger); break;
    case 3: lcdText(1, 1, "HAPPY"); drawHearts(pet.s.happy); break;
    default: {
      char buf[12];
      snprintf(buf, sizeof(buf), "DEX %u/%u", (unsigned)dexCount(), (unsigned)(CH_COUNT - 1));
      lcdText(1, 2, buf);
      lcdText(1, 9, "GEN"); lcdNumber(30, 9, generation);
      break;
    }
  }
}

void Game::drawDex() {
  char buf[4];
  snprintf(buf, sizeof(buf), "%u", (unsigned)dexIdx);
  lcdText(0, 0, buf);
  if (dexMask & (1u << dexIdx)) {
    const Sprite& sp = petSprite(dexIdx, frame, false);
    lcdSprite(sp, (32 - spriteW(sp)) / 2, 16 - sp.h);
  } else {
    lcdText(14, 6, "?");
  }
}

void Game::drawGameSel() {
  static const char* const NAMES[G_COUNT] = {"GUESS", "JUMP", "STOP"};
  uint8_t top = cursor == 0 ? 0 : cursor - 1;
  char buf[12];
  for (uint8_t i = 0; i < 2 && top + i < G_COUNT; i++) {
    snprintf(buf, sizeof(buf), "%s%s", (top + i == cursor) ? ">" : " ", NAMES[top + i]);
    lcdText(0, 2 + i * 7, buf);
  }
}

void Game::drawClock() {
  uint32_t tod = clock % 86400UL;
  char buf[12];
  bool colon = (mode == M_CLOCK_SET) || (clock & 1);
  snprintf(buf, sizeof(buf), "%02lu%c%02lu", (unsigned long)(tod / 3600), colon ? ':' : ' ',
           (unsigned long)((tod / 60) % 60));
  lcdText(6, 2, buf);
  if (mode == M_CLOCK_SET) { if (frame) lcdText(10, 9, "SET"); }
  else lcdText(2, 9, soundOn ? "SND ON" : "SND OFF");
}

void Game::drawGame() {
  uint32_t el = nowMs_ - gPhaseAt;
  char buf[12];

  if (gType == G_GUESS) {
    const Sprite& sp = petSprite(pet.s.ch, frame, false);
    int w = spriteW(sp);
    if (gPhase == 0) {
      lcdSprite(sp, (32 - w) / 2, 16 - sp.h);
      if (frame) { lcdText(0, 6, "<"); lcdText(29, 6, ">"); }
    } else if (gPhase == 1) {
      int x = gDir == 0 ? 0 : 32 - w;
      lcdSprite(petSprite(pet.s.ch, 0, false), x, 16 - sp.h);
      lcdText(gDir == 0 ? 26 : 3, 5, (gGuess == gDir) ? "O" : "X");
    } else {
      snprintf(buf, sizeof(buf), "%u:%u", (unsigned)gWins, (unsigned)(5 - gWins));
      lcdText(10, 2, buf);
      lcdText(gWins >= 3 ? 10 : 8, 9, gWins >= 3 ? "WIN" : "LOSE");
    }
    return;
  }

  if (gType == G_JUMP) {
    if (gPhase == 2) {
      snprintf(buf, sizeof(buf), "%u PT", (unsigned)jScore);
      lcdText(16 - ((int)strlen(buf) * 4 - 1) / 2, 2, buf);
      if (jNewBest) { if (frame) lcdText(6, 9, "BEST!"); }
      else { snprintf(buf, sizeof(buf), "HI %u", (unsigned)jumpBest); lcdText(16 - ((int)strlen(buf) * 4 - 1) / 2, 9, buf); }
      return;
    }
    for (int x = 0; x < 32; x++) if ((x + jScroll) % 4 != 0) lcdDot(x, 15);   // 흘러가는 땅
    for (int i = 0; i < 4; i++)
      if (obs[i].kind) lcdSprite(obs[i].kind == 1 ? S_ROCK : S_POST, obs[i].x, 15 - obsH(obs[i].kind));
    bool show = gPhase == 0 || ((el / 150) & 1);                                 // 부딪히면 깜빡임
    if (show) lcdSprite(((jScroll >> 1) & 1) || jJumping ? S_RUNNER_2 : S_RUNNER_1, RUNNER_X, 9 - jumpHeight());
    lcdNumber(31, 0, jScore);
    return;
  }

  // G_STOP
  if (gPhase == 2) {
    snprintf(buf, sizeof(buf), "%u/5", (unsigned)gWins);
    lcdText(10, 2, buf);
    lcdText(gWins >= 3 ? 10 : 8, 9, gWins >= 3 ? "WIN" : "LOSE");
    return;
  }
  lcdText(0, 0, "HIT");
  snprintf(buf, sizeof(buf), "%u", (unsigned)gWins);
  lcdText(13, 0, buf);
  for (int r = 0; r < 5; r++) if (r < gRound || (r == gRound && frame)) lcdDot(22 + r * 2, 2);
  for (int x = 0; x < 32; x++) { lcdDot(x, 8); lcdDot(x, 14); }
  for (int y = 8; y <= 14; y++) { lcdDot(0, y); lcdDot(31, y); }
  for (int x = 16 - sHalf; x <= 15 + sHalf; x++) for (int y = 10; y <= 12; y++) lcdDot(x, y);
  for (int y = 9; y <= 13; y++) lcd[y][sMarker] ^= 1;                           // 막대는 반전으로
  if (gPhase == 1 && ((el / 120) & 1)) lcdText(20, 0, sHit ? "OK" : "NO");
}

void Game::drawAnim() {
  uint32_t el = nowMs_ - animStart;
  const Sprite& sp = petSprite(pet.s.ch, (el / 300) & 1, false);
  int w = spriteW(sp);
  int cx = (32 - w) / 2, by = 16 - sp.h;

  switch (anim) {
    case A_EAT_MEAL:
    case A_EAT_SNACK: {
      const Sprite& food = anim == A_EAT_MEAL ? S_MEAL : S_SNACK;
      int fw = spriteW(food);
      int stage = (int)(el / 600); if (stage > 3) stage = 3;
      if (stage < 3) lcdSprite(food, 1, 16 - food.h, false, fw * stage / 3);
      lcdSprite(sp, 31 - w, by);
      break;
    }
    case A_REFUSE:
      lcdSprite(petSprite(pet.s.ch, 0, false), cx + (((el / 200) & 1) ? -2 : 2), by, ((el / 200) & 1));
      break;
    case A_HAPPY: {
      int dy = (sp.h <= 13 && ((el / 250) & 1)) ? -2 : 0;
      lcdSprite(petSprite(pet.s.ch, 0, false), cx, by + dy);
      if ((el / 250) & 1) lcdSprite(S_SPARKLE, 0, 1); else lcdSprite(S_SPARKLE, 27, 1);
      break;
    }
    case A_SAD:
      lcdSprite(petSprite(pet.s.ch, 0, false), cx, by);
      lcdText(21, 0, "...");
      break;
    case A_MEDICINE: {
      int px = 31 - w;
      lcdSprite(petSprite(pet.s.ch, 0, false), px, by);
      int sx = -10 + (int)(el * (uint32_t)(px - 1) / 1200);
      if (sx > px - 10) sx = px - 10;
      lcdSprite(S_SYRINGE, sx, 5);
      break;
    }
    case A_FLUSH: {
      int waveX = 32 - (int)(el * 42 / 1600);
      const Sprite& p0 = petSprite(pet.s.ch, 0, false);
      lcdSprite(p0, petX, 16 - p0.h);
      for (int i = 0; i < animOldPoops && i < 4; i++) {
        const int px = POOP_POS[i][0], py = POOP_POS[i][1];
        for (int r = 0; r < S_POOP.h; r++)
          for (int c = 0; c < 5; c++)
            if (S_POOP.rows[r][c] == '#' && px + c < waveX) lcdDot(px + c, py + r);
      }
      for (int y = 0; y < 16; y++) {
        int x = waveX + ((y >> 1) & 1);
        lcdDot(x, y); lcdDot(x + 1, y);
      }
      break;
    }
    case A_SCOLD_OK:
      lcdSprite(petSprite(pet.s.ch, 0, false), cx + ((el < 700 && ((el / 150) & 1)) ? 1 : 0), by);
      if ((el / 200) & 1) lcdText(1, 1, "!");
      break;
    case A_SCOLD_NO:
      lcdSprite(petSprite(pet.s.ch, 0, false), cx, by);
      lcdText(1, 1, "?");
      break;
    case A_HATCH:
      if (el < 1300) lcdSprite(S_EGG, 10 + (((el / 90) & 1) ? 1 : -1), 2);
      else if (el < 1600) { for (int y = 0; y < 16; y++) for (int x = 0; x < 32; x++) lcd[y][x] = 1; }
      else lcdSprite(S_BABY_1, 12, 9);
      break;
    case A_EVOLVE: {
      bool showOld = el < 1600 && ((el / 150) & 1);
      const Sprite& o = petSprite(showOld ? animOldCh : pet.s.ch, 0, false);
      lcdSprite(o, (32 - spriteW(o)) / 2, 16 - o.h);
      if (el >= 1600) { lcdSprite(S_SPARKLE, 0, 1); lcdSprite(S_SPARKLE, 27, 1); }
      break;
    }
    default:
      break;
  }
}

// ============================================================
//  실제 화면(128x64)으로 옮기기
// ============================================================
static inline void fbSet(uint8_t* fb, int x, int y, bool on) {
  if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
  uint8_t m = (uint8_t)(0x80 >> (x & 7));
  if (on) fb[y * 16 + (x >> 3)] |= m; else fb[y * 16 + (x >> 3)] &= (uint8_t)~m;
}

static void fbIcon(uint8_t* fb, const Sprite& s, int slot, bool inverted) {
  int w = spriteW(s);
  int sx = (slot % 4) * 32, sy = slot < 4 ? 0 : 56;
  int ix = sx + (32 - w) / 2, iy = sy + (slot < 4 ? 0 : 1);
  if (inverted)
    for (int y = sy; y < sy + 8; y++)
      for (int x = sx + 3; x < sx + 29; x++) fbSet(fb, x, y, true);
  for (int r = 0; r < s.h; r++)
    for (int c = 0; c < w; c++)
      if (s.rows[r][c] == '#') fbSet(fb, ix + c, iy + r, !inverted);
}

void Game::render(uint8_t* fb) {
  memset(fb, 0, 1024);
  if (!awake) return;

  lcdClear();
  switch (mode) {
    case M_MAIN:      drawPetScene(); break;
    case M_FEED:      drawMenu2("MEAL", "SNACK"); break;
    case M_LIGHT:     drawMenu2("ON", "OFF"); break;
    case M_GAMESEL:   drawGameSel(); break;
    case M_GAME:      drawGame(); break;
    case M_STATUS:    drawStatus(); break;
    case M_DEX:       drawDex(); break;
    case M_CLOCK:
    case M_CLOCK_SET: drawClock(); break;
    case M_RESET:     lcdText(4, 2, "RESET?"); lcdText(6, 9, "B:YES"); break;
    case M_ANIM:      drawAnim(); break;
  }

  for (int y = 0; y < 16; y++)
    for (int x = 0; x < 32; x++)
      if (lcd[y][x])
        for (int dy = 0; dy < LCD_DOT; dy++)
          for (int dx = 0; dx < LCD_DOT; dx++)
            fbSet(fb, LCD_X0 + x * LCD_PITCH + dx, LCD_Y0 + y * LCD_PITCH + dy, true);

  static const Sprite* const ICONS[8] = {
    &I_FEED, &I_LIGHT, &I_PLAY, &I_MEDICINE, &I_TOILET, &I_STATUS, &I_SCOLD, &I_CALL
  };
  for (int i = 0; i < 8; i++) {
    bool inv = (i == 7) ? pet.callActive() : (i == sel);
    fbIcon(fb, *ICONS[i], i, inv);
  }
}
