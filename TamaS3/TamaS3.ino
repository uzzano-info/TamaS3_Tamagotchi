// ============================================================
//  TamaS3 — ESP32-S3 N16R8 + 1.3인치 SH1106 OLED 다마고치 스타일 가상 펫
//  필요한 라이브러리: Adafruit GFX, Adafruit SH110X (로봇 눈 프로젝트에서 이미 설치됨)
//  보드 설정: ESP32S3 Dev Module
//
//  버튼   A(GPIO4) = 다음 아이콘   B(GPIO5) = 결정   C(GPIO6) = 취소
//  아이콘 위: 밥 / 불 / 놀이 / 약      아래: 화장실 / 상태 / 훈육 / 호출(누르지 않음)
//  아무 아이콘도 선택 안 한 상태에서 B = 시계 (시계 화면: A = 소리 켜기/끄기, C 길게 = 시계 맞추기)
//  A+B+C 동시에 3초 = 새 알로 다시 시작
// ============================================================
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>
#include <Preferences.h>
#include <WiFi.h>
#include <time.h>
#include "config.h"
#include "game.h"

Adafruit_SH1106G display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Preferences prefs;
Game game;

static uint8_t fb[1024];
static uint8_t lastFb[1024];
static uint16_t playingFreq = 0;
static uint32_t lastDraw = 0, lastSave = 0;
static bool pendingSave = false;

// ---- 버튼 (로봇 눈 코드와 같은 방식: 내부 풀업 + 30ms 디바운스) ----
static const uint8_t BTN_PINS[3] = {BTN_A_PIN, BTN_B_PIN, BTN_C_PIN};
static int lastReading[3] = {HIGH, HIGH, HIGH};
static int buttonState[3] = {HIGH, HIGH, HIGH};
static uint32_t lastDebounce[3] = {0, 0, 0};

static bool readButton(int i) {
  int reading = digitalRead(BTN_PINS[i]);
  if (reading != lastReading[i]) lastDebounce[i] = millis();
  if (millis() - lastDebounce[i] > 30) buttonState[i] = reading;
  lastReading[i] = reading;
  return buttonState[i] == LOW;   // 누르면 LOW
}

// ---- 화면에 짧은 안내 문구 ----
static void showMessage(const char* msg) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SH110X_WHITE);
  display.setCursor(4, 28);
  display.print(msg);
  display.display();
}

// ---- 와이파이로 현재 시각 받아오기 ----
static bool syncTime(uint32_t& localSec) {
  if (strlen(WIFI_SSID) == 0) return false;
  showMessage("Wi-Fi time sync...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) delay(200);
  bool ok = false;
  if (WiFi.status() == WL_CONNECTED) {
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    struct tm tmv;
    if (getLocalTime(&tmv, 8000)) {
      localSec = (uint32_t)(time(nullptr) + TZ_OFFSET_SEC);
      ok = true;
    }
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);              // 시간만 받고 와이파이는 꺼서 전기 아끼기
  Serial.println(ok ? "NTP OK" : "NTP failed");
  return ok;
}

// ---- 저장 / 불러오기 (ESP32 내부 플래시 NVS) ----
static void saveAll() {
  prefs.putBytes("pet", &game.pet.s, sizeof(PetState));
  prefs.putUInt("clock", game.clock);
  prefs.putBool("synced", game.clockSynced);
  prefs.putBool("snd", game.soundOn);
  prefs.putUShort("dex", game.dexMask);
  prefs.putUShort("gen", game.generation);
  prefs.putUShort("hi", game.jumpBest);
  lastSave = millis();
  pendingSave = false;
}

static bool loadPet(PetState& st) {
  size_t len = prefs.getBytesLength("pet");
  memset(&st, 0, sizeof(PetState));
  if (len == sizeof(PetState)) {
    prefs.getBytes("pet", &st, sizeof(PetState));
    return st.magic == PET_MAGIC && st.version == PET_VERSION;
  }
  if (len == PET_V1_SIZE) {                  // 1차 버전 저장 데이터 → 그대로 이어받기
    prefs.getBytes("pet", &st, PET_V1_SIZE);
    if (st.magic != PET_MAGIC || st.version != 1) return false;
    st.version = PET_VERSION;
    return true;
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < 3; i++) pinMode(BTN_PINS[i], INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  Wire.begin(SDA_PIN, SCL_PIN);
  delay(250);
  if (!display.begin(OLED_ADDR, true)) {
    Serial.println("OLED not found. Check wiring and address.");
    for (;;) delay(1000);
  }
  display.clearDisplay();
  display.display();

  prefs.begin("tamas3", false);
  uint32_t seed = esp_random();

  PetState st;
  bool loaded = loadPet(st);
  uint32_t savedClock = prefs.getUInt("clock", 12UL * 3600);
  bool savedSynced = prefs.getBool("synced", false);
  game.soundOn = prefs.getBool("snd", true);
  game.dexMask = prefs.getUShort("dex", 0);
  game.generation = prefs.getUShort("gen", 1);
  game.jumpBest = prefs.getUShort("hi", 0);
  game.speed = GAME_SPEED;
  game.screenTimeoutMs = (uint32_t)SCREEN_TIMEOUT_SEC * 1000UL;

  if (loaded) game.pet.s = st;
  else game.pet.newEgg(seed);

  uint32_t nowLocal = 0;
  bool ntp = syncTime(nowLocal);

  if (ntp) {
    // 꺼져 있던 시간만큼 펫 시간 따라잡기 (이전 저장 시각도 인터넷 시간이었을 때만)
    if (loaded && savedSynced && OFFLINE_CATCHUP && GAME_SPEED == 1 && nowLocal > savedClock) {
      uint32_t gap = nowLocal - savedClock;
      uint32_t maxGap = (uint32_t)MAX_CATCHUP_DAYS * 86400UL;
      if (gap > maxGap) gap = maxGap;
      showMessage("Catching up...");
      game.catchUp(nowLocal - gap, gap);
    }
    game.setClock(nowLocal, true);
  } else {
    game.setClock(savedClock, false);   // 와이파이 없으면 꺼져 있던 동안 시간이 멈춤
  }

  game.begin(millis(), seed);
  if (!ntp && !loaded) game.startClockSet();   // 처음 켰고 인터넷 시간이 없으면 시계부터 맞추기

  saveAll();
}

void loop() {
  uint32_t now = millis();

  bool btn[3];
  for (int i = 0; i < 3; i++) btn[i] = readButton(i);
  game.update(now, btn);

  // ---- 소리 ----
  uint16_t f = game.toneFreq();
  if (f != playingFreq) {
    if (playingFreq) noTone(BUZZER_PIN);
    if (f) tone(BUZZER_PIN, f);
    playingFreq = f;
  }

  // ---- 화면 (바뀐 경우에만 전송, 최대 약 25fps) ----
  if (now - lastDraw >= 40) {
    lastDraw = now;
    game.render(fb);
    if (memcmp(fb, lastFb, sizeof(fb)) != 0) {
      memcpy(lastFb, fb, sizeof(fb));
      display.clearDisplay();
      display.drawBitmap(0, 0, fb, SCREEN_WIDTH, SCREEN_HEIGHT, SH110X_WHITE);
      display.display();
    }
  }

  // ---- 저장: 중요한 일이 생기면 곧바로(최소 3초 간격), 평소엔 주기적으로 ----
  if (game.takeSaveRequest()) pendingSave = true;
  if ((pendingSave && now - lastSave >= 3000) || now - lastSave >= (uint32_t)SAVE_INTERVAL_SEC * 1000UL) {
    saveAll();
  }

  delay(5);
}
