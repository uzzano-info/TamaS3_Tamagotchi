#pragma once
// ============================================================
//  TamaS3 설정 — 여기 값만 바꾸면 됩니다
// ============================================================

// ---- 화면 (로봇 눈 프로젝트와 같은 배선) ----
#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  64
#define OLED_ADDR      0x3C
#define SDA_PIN        8
#define SCL_PIN        9

// ---- 버튼: 한쪽 다리 → GPIO, 반대쪽 → GND (내부 풀업 사용, 저항 필요 없음) ----
#define BTN_A_PIN      4    // A: 다음 아이콘 선택 (로봇 눈 버튼 자리 그대로)
#define BTN_B_PIN      5    // B: 결정
#define BTN_C_PIN      6    // C: 취소

// ---- 부저: 수동(passive) 부저 + → GPIO7, - → GND ----
#define BUZZER_PIN     7

// ---- 와이파이 시간 맞추기 (비워두면 와이파이 안 씀) ----
//  넣어두면 켤 때마다 인터넷 시간을 받아오고, 꺼져 있던 시간만큼 펫 시간도 흘러갑니다.
#define WIFI_SSID      ""
#define WIFI_PASS      ""
#define TZ_OFFSET_SEC  (9 * 3600)   // 한국 시간 (UTC+9)
#define OFFLINE_CATCHUP   1         // 1: 꺼져 있던 시간 따라잡기 / 0: 꺼져 있으면 펫 시간도 멈춤
#define MAX_CATCHUP_DAYS  14        // 이보다 오래 꺼져 있었으면 이만큼만 따라잡음

// ---- 기타 ----
#define SCREEN_TIMEOUT_SEC  120     // 버튼을 안 누르면 화면 끄기(OLED 번인 방지). 0 = 항상 켜짐
#define SAVE_INTERVAL_SEC   120     // 자동 저장 주기
#define GAME_SPEED          1       // 테스트용 배속. 1 = 실제 시간, 60 = 1분이 1시간
