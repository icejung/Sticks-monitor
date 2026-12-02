// ---------------------------------------------------------------------------
//  StackChan 한글 펌웨어 (Gemini 무료 등급 음성 비서)
//
//    Page 1 (얼굴)  : 스택찬 얼굴 — 아이들/듣는 중/생각 중/말하는 중 표정, 고개 끄덕임
//                     화면을 톡 누르면 말하기 시작 → 다시 톡 누르면 전송
//    Page 2 (대시보드): GitHub status.json — 날씨 / 삼성전자 / XRP / KODEX
//    Page 3 (답변)  : Gemini 답변 전문 (길면 자동으로 넘겨 보여 준다)
//
//  하드웨어 (M5Stack StackChan = CoreS3 본체)
//    - ESP32-S3 / 16MB Flash / 8MB PSRAM, 2.0" 320x240 터치 LCD (FT6336)
//    - 마이크 ES7210, 스피커 AW88298 (M5Unified 가 처리)
//    - 서보 2개 : Feetech SCS 시리얼, UART1 / TX=GPIO6 / RX=GPIO7 / 1Mbps
//                 좌우(yaw)=ID1, 위아래(pitch)=ID2, 위치 0~1000 (1스텝 ≈ 0.3125도)
//                 공식 펌웨어 기준 0점 = yaw 460, pitch 620
//    - 몸통 아래 RGB LED 12개 + 서보 전원 : PY32 I/O 익스팬더 (I2C 0x6F, 내부 I2C 11/12)
//                 핀0 = 서보 전원(HIGH=ON), 핀13 = LED 데이터
//    - 출처: github.com/m5stack/StackChan (firmware/main/hal/*)
//
//  조작 (버튼이 없는 기기라 전부 터치)
//    톡              : 얼굴 = 말하기 시작/전송, 대시보드 = 새로고침, 답변 = 다시 듣기
//    좌우로 넘기기    : 페이지 이동
//    3초 길게 누르기  : Wi-Fi 설정 모드 (AP "StackChan-Setup" + 192.168.4.1)
//
//  Wi-Fi 설정
//    - 휴대폰에서 저장한 값(Preferences/NVS)을 먼저 쓰고, 없으면 config 값을 쓴다.
//    - 저장된 값이 없거나 연결에 실패하면 자동으로 AP + 캡티브 포털을 연다.
// ---------------------------------------------------------------------------

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <math.h>

#include <algorithm>
#include <string>
#include <vector>

// textdatum_t / top_left / top_right / middle_center 등을 바로 쓰기 위해
using namespace lgfx::textdatum;

#if __has_include("stackchan_config.h")
  #include "stackchan_config.h"
#else
  #error "include/stackchan_config.example.h -> include/stackchan_config.h 로 복사한 뒤 GEMINI_API_KEY 를 채우세요."
#endif

// ----- 설정 기본값 (stackchan_config.h 에서 덮어쓸 수 있음) -----
#ifndef WIFI_SSID
  #define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
  #define WIFI_PASSWORD ""
#endif
#ifndef STATUS_URL
  #define STATUS_URL "https://raw.githubusercontent.com/icejung/Sticks-monitor/main/status.json"
#endif
#ifndef STATUS_REFRESH_MS
  #define STATUS_REFRESH_MS (5UL * 60UL * 1000UL)
#endif
#ifndef DISPLAY_ROTATION
  #define DISPLAY_ROTATION 1
#endif
#ifndef DISPLAY_BRIGHTNESS
  #define DISPLAY_BRIGHTNESS 150
#endif
#ifndef GEMINI_ENABLED
  #define GEMINI_ENABLED 1
#endif
#ifndef GEMINI_API_KEY
  #define GEMINI_API_KEY ""
#endif
#ifndef GEMINI_MODEL
  #define GEMINI_MODEL "gemini-3.5-flash-lite"
#endif
#ifndef GEMINI_RECORD_SEC
  #define GEMINI_RECORD_SEC 8
#endif
#ifndef GEMINI_MIC_WARMUP_MS
  #define GEMINI_MIC_WARMUP_MS 1200
#endif
#ifndef GEMINI_PROMPT
  #define GEMINI_PROMPT \
    "첨부한 한국어 음성 질문을 듣고 한국어로 답해라. 2~3문장, 90자 이내, 평문으로 핵심만."
#endif
#ifndef GEMINI_TTS_ENABLED
  #define GEMINI_TTS_ENABLED 1
#endif
#ifndef GEMINI_TTS_MODEL
  #define GEMINI_TTS_MODEL "gemini-2.5-flash-preview-tts"
#endif
#ifndef GEMINI_TTS_VOICE
  #define GEMINI_TTS_VOICE "Kore"
#endif
#ifndef GEMINI_TTS_SR
  #define GEMINI_TTS_SR 24000
#endif
#ifndef SPEAKER_VOLUME
  #define SPEAKER_VOLUME 180
#endif
#ifndef CHIME_ENABLED
  #define CHIME_ENABLED 1
#endif
#ifndef SERVO_ENABLED
  #define SERVO_ENABLED 1
#endif
#ifndef SERVO_YAW_CENTER
  #define SERVO_YAW_CENTER 460
#endif
#ifndef SERVO_PITCH_CENTER
  #define SERVO_PITCH_CENTER 620
#endif
#ifndef RGB_LED_ENABLED
  #define RGB_LED_ENABLED 1
#endif

// ---------------------------------------------------------------------------
//  화면 (2.0" 320x240 가로)
// ---------------------------------------------------------------------------
static constexpr int W = 320;
static constexpr int H = 240;
static constexpr int HEADER_H = 24;
static constexpr int FOOTER_H = 20;

// 색 (RGB565)
static constexpr uint16_t C_BG      = 0x0861;   // 아주 어두운 남색
static constexpr uint16_t C_PANEL   = 0x18C3;
static constexpr uint16_t C_PANEL2  = 0x2124;
static constexpr uint16_t C_FG      = 0xFFFF;
static constexpr uint16_t C_DIM     = 0x8C71;
static constexpr uint16_t C_ACCENT  = 0x07FF;   // 시안
static constexpr uint16_t C_UP      = 0xFB00;   // 상승 = 빨강(국내 관행)
static constexpr uint16_t C_DOWN    = 0x4D7F;   // 하락 = 파랑
static constexpr uint16_t C_OK      = 0x07E0;
static constexpr uint16_t C_WARN    = 0xFE60;
static constexpr uint16_t C_BAD     = 0xF800;

// 얼굴 색
static constexpr uint16_t C_HEAD    = 0xFF38;   // 크림색
static constexpr uint16_t C_HEAD_SH = 0xE653;   // 그림자
static constexpr uint16_t C_EYE     = 0x2124;
static constexpr uint16_t C_MOUTH   = 0x5861;
static constexpr uint16_t C_CHEEK   = 0xFB2C;
static constexpr uint16_t C_BLUSH   = 0xF9B6;

// ---------------------------------------------------------------------------
//  전역 상태
// ---------------------------------------------------------------------------
struct MarketRow {
  String name;
  String price;
  String change;
  int    dir = 0;
};

struct MonitorData {
  bool   valid = false;
  bool   loading = false;
  String updated;
  String note;
  String city;
  String condition;
  String air;
  float  temp = 0, high = 0, low = 0;
  int    humidity = 0;
  MarketRow markets[4];
  int    marketCount = 0;
  String error;
};
static MonitorData g_data;
static uint32_t    g_nextFetchAt = 0;

enum Page : uint8_t { P_FACE = 0, P_DASH = 1, P_ANSWER = 2 };
static int      g_page = P_FACE;
static bool     g_needDraw = true;
static uint32_t g_lastDrawAt = 0;
static uint32_t g_frame = 0;

// Gemini 상태
enum GemState : uint8_t { G_IDLE, G_WARMUP, G_REC, G_SEND, G_ANSWER, G_TTS, G_SPEAK, G_ERROR };
struct Gemini {
  GemState state = G_IDLE;
  uint32_t t0 = 0;
  size_t   samples = 0;
  String   text;
  String   err;
  int      scroll = 0;
  uint32_t scrollAt = 0;
  uint32_t speakAt = 0;
  uint32_t speakMs = 0;
};
static Gemini g_gem;

static constexpr size_t GEM_SR = 16000;
static int16_t* g_micBuf = nullptr;    // PSRAM: WAV 헤더(44) + PCM
static char*    g_body   = nullptr;    // PSRAM: HTTPS 요청 본문
static size_t   g_bodyCap = 0;

static char*    g_ttsResp    = nullptr;   // PSRAM: TTS 응답 JSON
static size_t   g_ttsRespCap = 0;
static int16_t* g_ttsPcm     = nullptr;   // PSRAM: 디코딩한 PCM
static uint32_t g_ttsRate    = GEMINI_TTS_SR;

static uint8_t  g_env[48];                // 말하는 동안 입 벌림 (TTS 파형 요약)
static bool     g_envOk = false;
static float    g_micLevel = 0;           // 듣는 동안 마이크 크기 0~1
static uint32_t g_recNextAt = 0;          // 다음 녹음 덩어리를 넣을 시각
static int16_t* g_lastChunk = nullptr;    // 방금 큐에 넣은 덩어리 (다음에 크기 측정)
static size_t   g_lastLen = 0;

static bool gemTtsFetch();
static void gemStopSpeak();
static size_t maxSamplesNow();
#if GEMINI_TTS_ENABLED
static void gemTtsFreePcm();
#endif

static lgfx::LGFX_Sprite  g_spr(&M5.Display);
static lgfx::LGFXBase*    g_ui = &M5.Display;
static bool               g_spriteOk = false;

// ---------------------------------------------------------------------------
//  작은 도우미
// ---------------------------------------------------------------------------
static void uiEnd() {
  g_ui->endWrite();
  if (g_spriteOk) { g_spr.pushSprite(0, 0); }
}

static void putText(const char* s, int x, int y, uint16_t fg, const lgfx::IFont* font,
                    textdatum_t datum = top_left) {
  g_ui->setFont(font);
  g_ui->setTextDatum(datum);
  g_ui->setTextColor(fg);
  g_ui->drawString(s, x, y);
}

// UTF-8 안전 줄바꿈 (지정한 폰트 기준 실제 픽셀 폭으로 계산)
static void wrapText(const String& text, int maxW, const lgfx::IFont* font,
                     std::vector<String>& out) {
  out.clear();
  g_ui->setFont(font);
  String line;
  size_t i = 0;
  while (i < text.length()) {
    unsigned char c = (unsigned char)text[i];
    size_t len = 1;
    if ((c & 0xE0) == 0xC0) len = 2;
    else if ((c & 0xF0) == 0xE0) len = 3;
    else if ((c & 0xF8) == 0xF0) len = 4;
    if (i + len > text.length()) len = 1;
    String ch = text.substring(i, i + len);
    i += len;

    if (ch == "\r") continue;
    if (ch == "\n") { out.push_back(line); line = ""; continue; }

    String test = line + ch;
    if (line.length() > 0 && g_ui->textWidth(test.c_str()) > maxW) {
      out.push_back(line);
      line = ch;
    } else {
      line = test;
    }
  }
  out.push_back(line);
}

static String fmtThousands(long v) {
  char raw[16];
  snprintf(raw, sizeof(raw), "%ld", v < 0 ? -v : v);
  String s(raw);
  String out;
  int n = s.length();
  for (int i = 0; i < n; ++i) {
    if (i > 0 && (n - i) % 3 == 0) out += ',';
    out += s[i];
  }
  return (v < 0 ? "-" : "") + out;
}

static String fmtNumber(float v, int decimals) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%.*f", decimals, (double)v);
  return String(buf);
}

static bool sameText(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }

static bool hasApiKey() {
  return strlen(GEMINI_API_KEY) >= 10 && !sameText(GEMINI_API_KEY, "YOUR_GEMINI_API_KEY");
}

// ---------------------------------------------------------------------------
//  몸 — PY32 I/O 익스팬더 (서보 전원 + RGB LED)
//    StackChan 공식 펌웨어 hal_io_expander.cpp 와 같은 레지스터를 쓴다.
//      0x02 버전 / 0x03·0x04 방향(1=출력) / 0x05·0x06 출력값
//      0x09·0x0A 풀업 / 0x13·0x14 드라이브(0=push-pull)
//      0x24  LED 개수 + bit6 = 갱신 / 0x30~ LED 색(2바이트 RGB565 × 개수)
//    핀0 = VM EN (서보 전원), 핀13 = LED 데이터
// ---------------------------------------------------------------------------
static constexpr uint8_t  IOE_ADDR = 0x6F;
static bool     g_ioeOk = false;
static uint16_t g_ledLast = 0xFFFF;

static bool ioeWrite8(uint8_t reg, uint8_t v) {
  return M5.In_I2C.writeRegister8(IOE_ADDR, reg, v, 400000);
}
static uint8_t ioeRead8(uint8_t reg) {
  return M5.In_I2C.readRegister8(IOE_ADDR, reg, 400000);
}
static void ioeWriteBit(uint8_t regL, uint8_t regH, uint8_t pin, bool on) {
  uint8_t reg = (pin < 8) ? regL : regH;
  uint8_t bit = pin & 7;
  uint8_t v = ioeRead8(reg);
  v = on ? (uint8_t)(v | (1u << bit)) : (uint8_t)(v & ~(1u << bit));
  ioeWrite8(reg, v);
}

static void ledFill(uint16_t rgb565) {
#if RGB_LED_ENABLED
  if (!g_ioeOk) return;
  if (rgb565 == g_ledLast) return;
  g_ledLast = rgb565;
  uint8_t buf[24];
  for (int i = 0; i < 12; ++i) {
    buf[i * 2]     = rgb565 & 0xFF;
    buf[i * 2 + 1] = (rgb565 >> 8) & 0xFF;
  }
  M5.In_I2C.writeRegister(IOE_ADDR, 0x30, buf, sizeof(buf), 400000);
  uint8_t cfg = ioeRead8(0x24);
  ioeWrite8(0x24, (uint8_t)(cfg | (1u << 6)));   // 갱신 트리거
#else
  (void)rgb565;
#endif
}

// ---------------------------------------------------------------------------
//  몸 — Feetech SCS 서보 (쓰기 전용, 공식 펌웨어와 같은 프로토콜)
//    패킷: FF FF ID LEN INSTR(0x03) ADDR DATA... CHK
//          LEN = DATA수 + 3,  CHK = ~(ID+LEN+INSTR+ADDR+DATA...) & 0xFF
//    위치: 0x2A 부터 [pos L,H][time L,H][speed L,H]
// ---------------------------------------------------------------------------
static bool     g_servoOk = false;

static void scsPacket(uint8_t id, const uint8_t* d, uint8_t n) {
  uint8_t len = (uint8_t)(n + 3);
  uint8_t sum = (uint8_t)(id + len + 0x03);
  uint8_t hdr[5] = {0xFF, 0xFF, id, len, 0x03};
  Serial1.write(hdr, sizeof(hdr));
  Serial1.write(d, n);
  for (uint8_t i = 0; i < n; ++i) sum = (uint8_t)(sum + d[i]);
  uint8_t chk = (uint8_t)(~sum);
  Serial1.write(&chk, 1);
  Serial1.flush();
}

static void servoWritePos(uint8_t id, uint16_t pos, uint16_t ms, uint16_t speed) {
  uint8_t d[7] = {0x2A,
                  (uint8_t)(pos & 0xFF), (uint8_t)(pos >> 8),
                  (uint8_t)(ms & 0xFF),  (uint8_t)(ms >> 8),
                  (uint8_t)(speed & 0xFF), (uint8_t)(speed >> 8)};
  scsPacket(id, d, sizeof(d));
}

// 각도(도) → 위치값. 1도 ≈ 3.2스텝 (0.3125도/스텝)
static void servoGo(int yawDeg, int pitchDeg, int ms) {
#if SERVO_ENABLED
  if (!g_servoOk) return;
  int yaw   = SERVO_YAW_CENTER + (int)lroundf(yawDeg * 3.2f);
  int pitch = SERVO_PITCH_CENTER + (int)lroundf(pitchDeg * 3.2f);
  // 공식 펌웨어의 가동 범위 안에서만 움직인다 (부딪히지 않게 여유를 둔다)
  if (yaw < 60) yaw = 60;
  if (yaw > 860) yaw = 860;
  if (pitch < 632) pitch = 632;    // 3.7도
  if (pitch > 880) pitch = 880;    // 81도
  servoWritePos(1, (uint16_t)yaw, (uint16_t)ms, 0);
  servoWritePos(2, (uint16_t)pitch, (uint16_t)ms, 0);
#else
  (void)yawDeg; (void)pitchDeg; (void)ms;
#endif
}

// 표정/동작 시나리오: 작은 스텝 목록을 순서대로 실행한다 (비블로킹)
struct ServoStep { int8_t yaw; int8_t pitch; uint16_t holdMs; };
static ServoStep g_steps[8];
static int        g_stepN = 0;
static int        g_stepI = 0;
static uint32_t   g_stepAt = 0;
static uint32_t   g_idleAt = 0;

static void servoSequence(const ServoStep* s, int n) {
  if (n > (int)(sizeof(g_steps) / sizeof(g_steps[0]))) n = sizeof(g_steps) / sizeof(g_steps[0]);
  for (int i = 0; i < n; ++i) g_steps[i] = s[i];
  g_stepN = n;
  g_stepI = 0;
  g_stepAt = millis();
}

static bool servoBusy() { return g_stepI < g_stepN; }

static void servoUpdate() {
#if SERVO_ENABLED
  if (!g_servoOk) return;

  if (servoBusy()) {
    while (g_stepI < g_stepN && millis() - g_stepAt >= g_steps[g_stepI].holdMs) {
      servoGo(g_steps[g_stepI].yaw, g_steps[g_stepI].pitch, 500);
      g_stepI++;
      g_stepAt = millis();
    }
    if (!servoBusy()) g_idleAt = millis();
    return;
  }

  // 가만히 있을 때: 12~18초마다 아주 천천히 좌우를 둘러본다
  uint32_t wait = 12000 + (g_frame % 7) * 1000;
  if (millis() - g_idleAt < wait) return;
  g_idleAt = millis();
  static const ServoStep sway[] = {
      { 12,  4, 0}, { 12,  4, 1100}, { -8, 4, 0}, { -8,  4, 1400}, { 0, 4, 0}, { 0, 4, 900}};
  servoSequence(sway, sizeof(sway) / sizeof(sway[0]));
#endif
}

// 표정에 맞춘 몸동작
static void bodyReact(GemState st) {
  if (st == G_REC || st == G_WARMUP) {
    static const ServoStep up[] = {{0, 10, 0}, {0, 10, 400}};
    servoSequence(up, sizeof(up) / sizeof(up[0]));
  } else if (st == G_SEND) {
    static const ServoStep tilt[] = {{-10, 6, 0}, {-10, 6, 500}};
    servoSequence(tilt, sizeof(tilt) / sizeof(tilt[0]));
  } else if (st == G_ANSWER) {
    static const ServoStep nod[] = {{0, 16, 0}, {0, 16, 260}, {0, 4, 0}, {0, 4, 260},
                                    {0, 14, 0}, {0, 14, 220}, {0, 6, 0}, {0, 6, 300}};
    servoSequence(nod, sizeof(nod) / sizeof(nod[0]));
  } else if (st == G_ERROR) {
    static const ServoStep down[] = {{0, 0, 0}, {0, 0, 600}};
    servoSequence(down, sizeof(down) / sizeof(down[0]));
  } else {
    static const ServoStep home[] = {{0, 6, 0}, {0, 6, 500}};
    servoSequence(home, sizeof(home) / sizeof(home[0]));
  }
}

static void bodyInit() {
  // PY32 는 부팅이 느려서 몇 번 더 물어본다 (공식 펌웨어도 최대 1.2초 재시도)
  uint8_t ver = 0;
  for (int i = 0; i < 6; ++i) {
    ver = ioeRead8(0x02);
    if (ver != 0x00 && ver != 0xFF) break;
    delay(200);
  }
  g_ioeOk = (ver != 0x00 && ver != 0xFF);
  Serial.printf("[body] IO 확장 버전 0x%02X %s\n", ver, g_ioeOk ? "OK" : "없음");

  if (g_ioeOk) {
    // 서보 전원 (핀 0) — HIGH = ON
    ioeWriteBit(0x03, 0x04, 0, true);
    ioeWriteBit(0x09, 0x0A, 0, true);
    ioeWriteBit(0x05, 0x06, 0, true);
    delay(400);                            // 서보가 켜지고 준비될 시간

    // RGB LED (핀 13, 12개)
    ioeWriteBit(0x03, 0x04, 13, true);
    ioeWriteBit(0x09, 0x0A, 13, true);
    ioeWriteBit(0x13, 0x14, 13, false);   // push-pull
    ioeWrite8(0x24, 12);                  // LED 개수
    ledFill(0x0000);
  }

#if SERVO_ENABLED
  // 서보 전원을 켜 주는 I/O 익스팬더가 있을 때만 버스를 연다 (맨 CoreS3 단독이면 건너뜀)
  if (g_ioeOk) {
    Serial1.begin(1000000, SERIAL_8N1, 7, 6);   // RX=GPIO7, TX=GPIO6
    delay(50);
    g_servoOk = true;
    servoGo(0, 6, 700);
    static const ServoStep hello[] = {{0, 6, 0}, {0, 18, 0}, {0, 18, 300}, {0, 6, 0}, {0, 6, 600}};
    servoSequence(hello, sizeof(hello) / sizeof(hello[0]));
  }
#endif
}

// ---------------------------------------------------------------------------
//  status.json 받아오기 (HTTPS, 토큰 불필요)
// ---------------------------------------------------------------------------
static String formatPrice(JsonVariant v, const char* currency) {
  float p = v | 0.0f;
  if (sameText(currency, "USD")) {
    return fmtNumber(p, p < 10 ? 4 : 2);
  }
  return fmtThousands((long)lroundf(p));
}

static bool parseStatus(const String& payload) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload);
  if (err) return false;

  g_data.updated = String((const char*)(doc["updated"] | ""));
  g_data.note    = String((const char*)(doc["note"] | ""));

  JsonObject w = doc["weather"];
  if (!w.isNull()) {
    g_data.city      = String((const char*)(w["city"] | ""));
    g_data.condition = String((const char*)(w["condition"] | ""));
    g_data.air       = String((const char*)(w["air"] | ""));
    g_data.temp      = w["temp"] | 0.0f;
    g_data.high      = w["high"] | 0.0f;
    g_data.low       = w["low"]  | 0.0f;
    g_data.humidity  = w["humidity"] | 0;
  }

  g_data.marketCount = 0;
  JsonArray arr = doc["markets"];
  for (JsonObject m : arr) {
    if (g_data.marketCount >= 4) break;
    MarketRow& row = g_data.markets[g_data.marketCount++];
    row.name   = String((const char*)(m["name"] | "?"));
    row.price  = formatPrice(m["price"], (const char*)(m["currency"] | "KRW"));
    float chg  = m["change"] | 0.0f;
    char buf[24];
    snprintf(buf, sizeof(buf), "%+.2f%%", chg);
    row.change = String(buf);
    row.dir    = (chg > 0.001f) ? 1 : (chg < -0.001f ? -1 : 0);
  }

  g_data.valid = true;
  g_data.error = "";
  return true;
}

static bool fetchStatus(bool showBoot);

// ---------------------------------------------------------------------------
//  부팅 화면
// ---------------------------------------------------------------------------
static void bootScreen(const char* msg) {
  g_ui->startWrite();
  g_ui->fillScreen(C_BG);
  putText("StackChan", 10, 12, C_ACCENT, &fonts::efontKR_16_b);
  putText(msg, 10, H / 2, C_FG, &fonts::efontKR_16);
  g_ui->fillRect(10, H - 40, (int)(strlen(msg) % 7) * 20 + 20, 3, C_ACCENT);
  uiEnd();
}

// ---------------------------------------------------------------------------
//  Wi-Fi 자격증명 — 휴대폰에서 저장한 NVS 값이 우선, config 는 예비
// ---------------------------------------------------------------------------
static constexpr const char* WIFI_NVS_NS      = "wifi";
static constexpr uint32_t    WIFI_BOOT_TIMEOUT = 15000;

static String g_ssid;
static String g_pass;

static bool isPlaceholder(const char* s) {
  return !s || !*s || sameText(s, "YOUR_WIFI_SSID") || sameText(s, "YOUR_WIFI_PASSWORD");
}

static bool loadSavedWifi(String& ssid, String& pass) {
  Preferences prefs;
  if (!prefs.begin(WIFI_NVS_NS, true)) return false;
  ssid = prefs.getString("ssid", "");
  pass = prefs.getString("pass", "");
  prefs.end();
  ssid.trim();
  return ssid.length() > 0;
}

static void storeWifi(const String& ssid, const String& pass) {
  Preferences prefs;
  if (!prefs.begin(WIFI_NVS_NS, false)) return;
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
}

static void clearStoredWifi() {
  Preferences prefs;
  if (!prefs.begin(WIFI_NVS_NS, false)) return;
  prefs.clear();
  prefs.end();
}

static bool resolveWifi() {
  String ssid, pass;
  if (loadSavedWifi(ssid, pass)) { g_ssid = ssid; g_pass = pass; return true; }
  if (!isPlaceholder(WIFI_SSID)) { g_ssid = WIFI_SSID; g_pass = WIFI_PASSWORD; return true; }
  g_ssid = "";
  g_pass = "";
  return false;
}

static bool wifiConnect(uint32_t timeoutMs = WIFI_BOOT_TIMEOUT) {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (!g_ssid.length() && !resolveWifi()) {
    g_data.error = "Wi-Fi 미설정";
    return false;
  }

  bootScreen("Wi-Fi 연결 중…");
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(g_ssid.c_str(), g_pass.c_str());

  uint32_t t0 = millis();
  int tick = 0;
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) {
    delay(250);
    if (++tick % 4 == 0) {
      char b[48];
      snprintf(b, sizeof(b), "Wi-Fi 연결 중%.*s", (tick / 4) % 10, "..........");
      bootScreen(b);
    }
  }
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect(false, false);
    g_data.error = "Wi-Fi 연결 실패";
    return false;
  }
  Serial.printf("[wifi] %s 연결됨, IP %s\n", g_ssid.c_str(), WiFi.localIP().toString().c_str());
  return true;
}

// ---------------------------------------------------------------------------
//  휴대폰 Wi-Fi 설정 (SoftAP + Captive Portal)
// ---------------------------------------------------------------------------
static constexpr const char* AP_SSID = "StackChan-Setup";
static const IPAddress AP_IP(192, 168, 4, 1);
static const IPAddress AP_MASK(255, 255, 255, 0);

static WebServer g_http(80);
static DNSServer g_dns;

static int      g_apClients  = -1;
static bool     g_apScanning = false;
static bool     g_apPosting  = false;
static String   g_apSavedSsid;
static uint32_t g_apNextDraw = 0;

static String htmlEscape(const String& in) {
  String out;
  out.reserve(in.length() + 8);
  for (size_t i = 0; i < in.length(); ++i) {
    char c = in[i];
    switch (c) {
      case '&':  out += "&amp;";  break;
      case '<':  out += "&lt;";   break;
      case '>':  out += "&gt;";   break;
      case '"':  out += "&quot;"; break;
      case '\'': out += "&#39;";  break;
      default:   out += c;
    }
  }
  return out;
}

struct ApNet { String ssid; int rssi; bool enc; };

static String scanNetworksJson() {
  std::vector<ApNet> nets;
  int n = WiFi.scanNetworks(false, true, false, 120);
  if (n > 0) {
    nets.reserve(n);
    for (int i = 0; i < n; ++i) {
      String s = WiFi.SSID(i);
      if (!s.length()) continue;
      nets.push_back({s, (int)WiFi.RSSI(i), WiFi.encryptionType(i) != WIFI_AUTH_OPEN});
    }
  }
  WiFi.scanDelete();

  std::sort(nets.begin(), nets.end(),
            [](const ApNet& a, const ApNet& b) { return a.rssi > b.rssi; });

  JsonDocument doc;
  JsonArray arr = doc["nets"].to<JsonArray>();
  std::vector<String> seen;
  for (const ApNet& net : nets) {
    bool dup = false;
    for (const String& s : seen) if (s == net.ssid) { dup = true; break; }
    if (dup) continue;
    seen.push_back(net.ssid);
    JsonObject o = arr.add<JsonObject>();
    o["s"] = net.ssid;
    o["r"] = net.rssi;
    o["e"] = net.enc;
  }
  doc["err"] = (n < 0);

  String out;
  serializeJson(doc, out);
  return out;
}

// ---------- 320x240 설정 안내 화면 ----------
static void drawApSetup() {
  g_ui->startWrite();
  g_ui->fillScreen(C_BG);
  g_ui->fillRect(0, 0, W, HEADER_H, C_PANEL);
  putText(g_apPosting ? "Wi-Fi 저장됨" : "Wi-Fi 설정", 8, 4, C_ACCENT, &fonts::efontKR_16_b);

  putText("AP: StackChan-Setup", 10, 36, C_FG, &fonts::efontKR_16_b);
  putText("192.168.4.1", W - 10, 36, C_ACCENT, &fonts::efontKR_16_b, top_right);

  putText("1) 휴대폰 Wi-Fi 목록에서 StackChan-Setup 접속", 10, 70, C_DIM, &fonts::efontKR_12);
  putText("2) 브라우저에서 192.168.4.1 열기", 10, 92, C_DIM, &fonts::efontKR_12);
  putText("3) 집 Wi-Fi(2.4GHz) 고르고 비밀번호 입력", 10, 114, C_DIM, &fonts::efontKR_12);

  String status;
  uint16_t col = C_WARN;
  if (g_apPosting) {
    status = g_apSavedSsid + " 로 재시작 중…";
    col = C_OK;
  } else if (g_apScanning) {
    status = "주변 Wi-Fi 검색 중…";
    col = C_ACCENT;
  } else if (g_apClients > 0) {
    status = "휴대폰 연결됨 · 192.168.4.1";
    col = C_OK;
  } else {
    status = "휴대폰을 StackChan-Setup 에 연결하세요";
  }
  putText(status.c_str(), 10, H - FOOTER_H - 8, col, &fonts::efontKR_12);

  uiEnd();
}

// ---------- 포털 페이지 ----------
static const char AP_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="ko"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#0b0f14">
<title>StackChan Wi-Fi 설정</title>
<style>
:root{color-scheme:dark}
*{box-sizing:border-box}
body{margin:0;padding:18px 16px 44px;background:#0b0f14;color:#e8eef5;
 font:16px/1.45 -apple-system,BlinkMacSystemFont,"Apple SD Gothic Neo","Malgun Gothic","Noto Sans KR",sans-serif}
h1{margin:0 0 6px;font-size:20px}
.sub{margin:0 0 14px;color:#9fb0c3;font-size:14px}
.sub b{color:#5ee7ff}
.card{background:#141c26;border:1px solid #22303f;border-radius:14px;padding:12px;margin:0 0 14px}
.card h2{margin:0 0 8px;font-size:13px;color:#9fb0c3;font-weight:600;letter-spacing:.02em}
ul{list-style:none;margin:0;padding:0;max-height:44vh;overflow:auto}
li.net{display:flex;align-items:center;gap:10px;padding:12px 10px;border-radius:10px;cursor:pointer}
li.net:active{background:#1d2836}
li.net .nm{flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
li.net .sig{color:#5ee7ff;font-size:12px;letter-spacing:1px}
li.net .lk{font-size:13px;opacity:.7}
li.dim{color:#7e8fa3;padding:12px 10px;font-size:14px}
button{width:100%;padding:14px;border-radius:12px;border:0;background:#1f7ae0;color:#fff;font-size:16px;font-weight:600}
button.ghost{background:transparent;border:1px solid #33465c;color:#9fb0c3;font-size:14px;padding:12px}
button.scan{background:#1a2634;color:#cfe3f5;font-size:14px;padding:11px;margin:10px 0 0}
label{display:block;margin:12px 0 0;font-size:13px;color:#9fb0c3}
input[type=text],input[type=password]{width:100%;margin-top:6px;padding:13px 12px;font-size:16px;border-radius:12px;
 border:1px solid #2b3d51;background:#0f1620;color:#e8eef5}
input:focus{outline:2px solid #1f7ae0;border-color:#1f7ae0}
.chk{display:flex;align-items:center;gap:8px;font-size:13px;color:#9fb0c3;margin-top:10px}
.chk input{width:auto;margin:0}
.tip{font-size:12px;color:#7e8fa3;margin:8px 0 0}
</style></head>
<body>
<h1>StackChan Wi-Fi 설정</h1>
<p class="sub">집 Wi-Fi(<b>2.4GHz</b>)를 고르고 비밀번호를 넣으면, 스택찬이 재시작하며 연결합니다.</p>
<!--EXTRA-->
<div class="card">
  <h2>주변 Wi-Fi</h2>
  <ul id="list"><li class="dim">찾는 중…</li></ul>
  <button class="scan" type="button" onclick="scan()">다시 찾기</button>
</div>
<form class="card" method="POST" action="/save">
  <h2>직접 입력</h2>
  <label>SSID (네트워크 이름)
    <input id="ssid" name="ssid" type="text" value="<!--SSIDVAL-->" autocomplete="off" autocapitalize="none" spellcheck="false" placeholder="예: iptime">
  </label>
  <label>비밀번호
    <input id="pass" name="pass" type="password" autocomplete="off" placeholder="없으면 비워 두세요">
  </label>
  <label class="chk"><input type="checkbox" onchange="pw(this.checked)">비밀번호 보기</label>
  <p class="tip">5GHz 네트워크는 목록에 나오지 않습니다. 기기는 2.4GHz만 잡습니다.</p>
  <div style="margin-top:14px"><button type="submit">저장하고 연결</button></div>
</form>
<form method="POST" action="/forget" onsubmit="return confirm('저장된 Wi-Fi 설정을 지우고 재시작할까요?')">
  <button class="ghost" type="submit">저장된 설정 지우기</button>
</form>
<script>
function bars(r){if(r>=-55)return'▮▮▮▮';if(r>=-67)return'▮▮▮';if(r>=-78)return'▮▮';if(r>=-90)return'▮';return'·';}
function pick(name){document.getElementById('ssid').value=name;
  document.getElementById('ssid').scrollIntoView({behavior:'smooth',block:'center'});
  setTimeout(function(){document.getElementById('pass').focus();},350);}
function pw(v){document.getElementById('pass').type=v?'text':'password';}
function scan(){
  var ul=document.getElementById('list');
  ul.innerHTML='<li class="dim">찾는 중… (2~5초)</li>';
  fetch('/scan').then(function(r){return r.json();}).then(function(d){
    var nets=(d&&d.nets)||[];
    if(!nets.length){ul.innerHTML='<li class="dim">찾은 네트워크가 없습니다. 공유기 2.4GHz 설정을 확인하세요.</li>';return;}
    ul.innerHTML='';
    nets.forEach(function(n){
      var li=document.createElement('li');li.className='net';
      var lk=document.createElement('span');lk.className='lk';lk.textContent=n.e?'🔒':'';
      var nm=document.createElement('span');nm.className='nm';nm.textContent=n.s;
      var sg=document.createElement('span');sg.className='sig';sg.textContent=bars(n.r);
      li.appendChild(lk);li.appendChild(nm);li.appendChild(sg);
      li.onclick=function(){pick(n.s);};
      ul.appendChild(li);
    });
  }).catch(function(){ul.innerHTML='<li class="dim">목록을 받지 못했습니다. 다시 찾기를 눌러 주세요.</li>';});
}
scan();
</script>
</body></html>)HTML";

static void apHandleRoot() {
  String savedSsid, savedPass;
  String extra;
  if (loadSavedWifi(savedSsid, savedPass)) {
    extra  = "<div class=\"card\"><h2>저장된 Wi-Fi</h2><p style=\"margin:0;font-size:15px\">";
    extra += htmlEscape(savedSsid);
    extra += "</p><p class=\"tip\">이 화면이 떴다면 연결에 실패한 것입니다. 비밀번호를 다시 확인해 주세요.</p></div>";
  } else if (!isPlaceholder(WIFI_SSID)) {
    extra  = "<div class=\"card\"><h2>config 기본값</h2><p style=\"margin:0;font-size:15px\">";
    extra += htmlEscape(String(WIFI_SSID));
    extra += "</p><p class=\"tip\">여기서 저장한 값이 다음부터 우선합니다.</p></div>";
  }

  String page = String(AP_PAGE);
  page.replace("<!--EXTRA-->", extra);
  page.replace("<!--SSIDVAL-->", htmlEscape(savedSsid));
  g_http.send(200, "text/html; charset=utf-8", page);
}

static void apHandleScan() {
  g_apScanning = true;
  g_apNextDraw = 0;
  drawApSetup();
  String json = scanNetworksJson();
  g_apScanning = false;
  g_apNextDraw = 0;
  g_http.send(200, "application/json; charset=utf-8", json);
}

static void apHandleSave() {
  String ssid = g_http.arg("ssid");
  String pass = g_http.arg("pass");
  ssid.trim();
  if (pass.length() > 63) pass = pass.substring(0, 63);

  if (!ssid.length()) {
    g_http.send(200, "text/html; charset=utf-8",
                "<!doctype html><meta charset=\"utf-8\"><p>SSID 가 비어 있습니다. 뒤로 가서 다시 입력해 주세요.</p>");
    return;
  }

  storeWifi(ssid, pass);
  g_apSavedSsid = ssid;
  g_apPosting = true;
  g_apNextDraw = 0;
  drawApSetup();
  Serial.printf("[wifi] 저장: %s (다시 시작)\n", ssid.c_str());

  String html;
  html += "<!doctype html><html lang=\"ko\"><head><meta charset=\"utf-8\">";
  html += "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
  html += "<title>저장 완료</title><style>body{margin:0;padding:28px 20px;background:#0b0f14;";
  html += "color:#e8eef5;font:16px/1.5 -apple-system,'Apple SD Gothic Neo','Malgun Gothic',sans-serif}";
  html += "h1{font-size:20px}b{color:#5ee7ff}p{color:#9fb0c3}</style></head><body>";
  html += "<h1>저장했습니다</h1><p><b>" + htmlEscape(ssid) + "</b> 에 연결을 시도합니다.</p>";
  html += "<p>스택찬이 재시작되고 10~20초 뒤 화면을 확인하세요. 연결에 실패하면 ";
  html += "다시 <b>StackChan-Setup</b> 이 나타납니다.</p></body></html>";
  g_http.send(200, "text/html; charset=utf-8", html);

  delay(2500);
  ESP.restart();
}

static void apHandleForget() {
  clearStoredWifi();
  Serial.println("[wifi] 저장된 자격증명 삭제, 다시 시작");
  g_http.send(200, "text/html; charset=utf-8",
              "<!doctype html><meta charset=\"utf-8\"><p>저장된 설정을 지웠습니다. 기기를 재시작합니다.</p>");
  delay(1500);
  ESP.restart();
}

static void apHandleNotFound() {
  g_http.sendHeader("Location", "http://192.168.4.1/", false);
  g_http.send(302, "text/plain", "");
}

[[noreturn]] static void enterApSetup() {
  Serial.println("[wifi] AP 설정 모드 시작");
  M5.Speaker.end();
  ledFill(0x0000);

  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.disconnect(false, false);
  WiFi.setSleep(false);
  WiFi.softAPConfig(AP_IP, AP_IP, AP_MASK);
  if (!WiFi.softAP(AP_SSID, nullptr, 1, 0, 4)) {
    bootScreen("AP 시작 실패");
    delay(3000);
    ESP.restart();
  }
  WiFi.softAPsetHostname("stackchan");

  g_dns.start(53, "*", AP_IP);

  g_http.on("/", HTTP_GET, apHandleRoot);
  g_http.on("/scan", HTTP_GET, apHandleScan);
  g_http.on("/save", HTTP_POST, apHandleSave);
  g_http.on("/forget", HTTP_POST, apHandleForget);
  g_http.on("/favicon.ico", HTTP_GET, []() { g_http.send(204); });
  g_http.onNotFound(apHandleNotFound);
  g_http.begin();

  g_apClients = -1;
  g_apNextDraw = 0;
  for (;;) {
    g_dns.processNextRequest();
    g_http.handleClient();

    int clients = WiFi.softAPgetStationNum();
    if (clients != g_apClients) { g_apClients = clients; g_apNextDraw = 0; }
    if ((int32_t)(millis() - g_apNextDraw) >= 0) {
      g_apNextDraw = millis() + 500;
      drawApSetup();
    }
    delay(2);
  }
}

// ---------------------------------------------------------------------------
//  status.json 가져오기 (Wi-Fi / AP 코드 뒤에 둔다)
// ---------------------------------------------------------------------------
static bool fetchStatus(bool showBoot) {
  if (!wifiConnect()) { g_data.error = "Wi-Fi 연결 실패"; g_data.valid = false; return false; }

  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(10);

  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(15000);
  http.setUserAgent("StackChan-Monitor/1.0");

  if (!http.begin(client, STATUS_URL)) {
    g_data.error = "요청 생성 실패";
    g_data.valid = false;
    return false;
  }

  if (showBoot) bootScreen("status.json 받는 중…");
  int code = http.GET();
  if (code != 200) {
    char buf[40];
    snprintf(buf, sizeof(buf), "status.json HTTP %d", code);
    g_data.error = String(buf);
    g_data.valid = false;
    http.end();
    client.stop();
    return false;
  }

  String payload = http.getString();
  http.end();
  client.stop();

  if (!parseStatus(payload)) {
    g_data.error = "status.json 형식 오류";
    g_data.valid = false;
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
//  얼굴
// ---------------------------------------------------------------------------
enum FaceExpr : uint8_t { F_IDLE, F_LISTEN, F_THINK, F_SPEAK, F_HAPPY, F_SAD };
enum FaceTone : uint8_t { LED_OFF, LED_IDLE, LED_LISTEN, LED_THINK, LED_SPEAK, LED_ERROR };
static FaceTone g_ledTone = LED_OFF;

static FaceExpr faceExpr() {
  switch (g_gem.state) {
    case G_WARMUP:
    case G_REC:    return F_LISTEN;
    case G_SEND:   return F_THINK;
    case G_TTS:
    case G_SPEAK:  return F_SPEAK;
    case G_ERROR:  return F_SAD;
    case G_ANSWER: return F_HAPPY;
    default:       return F_IDLE;
  }
}

static void setTone(FaceTone t) {
  if (t == g_ledTone) return;
  g_ledTone = t;
  switch (t) {
    case LED_IDLE:   ledFill(0x2945); break;   // 아주 은은한 남색
    case LED_LISTEN: ledFill(0x07F3); break;   // 시안
    case LED_THINK:  ledFill(0x6019); break;   // 보라
    case LED_SPEAK:  ledFill(0xF5A2); break;   // 따뜻한 주황
    case LED_ERROR:  ledFill(0xF000); break;   // 빨강
    default:         ledFill(0x0000); break;
  }
}

// 입 벌림 정도 (말하는 동안 TTS 파형에서)
static float mouthLevel() {
  if (!g_envOk || g_gem.state != G_SPEAK) return 0.0f;
  uint32_t el = millis() - g_gem.speakAt;
  uint32_t total = g_gem.speakMs ? g_gem.speakMs : 1;
  if (el > total) el = total;
  int idx = (int)((uint64_t)el * 48 / total);
  if (idx < 0) idx = 0;
  if (idx > 47) idx = 47;
  return g_env[idx] / 255.0f;
}

static constexpr int FACE_CX = 160;
static constexpr int FACE_CY = 96;
static constexpr int FACE_W  = 176;
static constexpr int FACE_H  = 142;

static void drawEye(int cx, int cy, float open, int look, uint16_t col) {
  if (open < 0.12f) {
    g_ui->fillRoundRect(cx - 20, cy - 2, 40, 5, 2, col);
    return;
  }
  int rx = 20;
  int ry = (int)(26 * open);
  if (ry < 4) ry = 4;
  g_ui->fillEllipse(cx + look, cy, rx, ry, col);
  if (ry > 8) {
    g_ui->fillCircle(cx + look - 7, cy - ry / 3, 5, C_FG);
  }
}

static void drawMouth(FaceExpr e, int cx, int cy) {
  switch (e) {
    case F_IDLE:
      g_ui->drawArc(cx, cy - 8, 21, 26, 30, 150, C_MOUTH);
      break;
    case F_HAPPY:
      g_ui->fillArc(cx, cy - 10, 12, 26, 15, 165, C_MOUTH);
      g_ui->fillArc(cx, cy - 2, 4, 14, 20, 160, C_BLUSH);
      break;
    case F_LISTEN:
      g_ui->fillEllipse(cx, cy, 11, 13, C_MOUTH);
      g_ui->fillEllipse(cx, cy + 4, 7, 6, C_BLUSH);
      break;
    case F_THINK:
      g_ui->fillRoundRect(cx - 14, cy - 2, 28, 6, 3, C_MOUTH);
      break;
    case F_SPEAK: {
      float lv = mouthLevel();
      int h = 4 + (int)(lv * 18.0f);
      g_ui->fillEllipse(cx, cy, 14 + (int)(lv * 4), h, C_MOUTH);
      if (h > 10) g_ui->fillEllipse(cx, cy + h / 3, 8, h / 3, C_BLUSH);
      break;
    }
    case F_SAD:
      g_ui->drawArc(cx, cy + 14, 16, 20, 215, 325, C_MOUTH);
      break;
  }
}

static void drawFacePage() {
  const uint32_t now = millis();
  const FaceExpr e = faceExpr();

  // 배경: 머리 뒤 은은한 빛 (RGB565 직접 지정 — 밝으면 눈에 거슬리므로 아주 어둡게)
  g_ui->fillRect(0, 0, W, H, C_BG);
  uint16_t halo = C_BG;
  if (e == F_LISTEN)      halo = 0x0125;   // 아주 어두운 청록
  else if (e == F_SPEAK)  halo = 0x20C1;   // 아주 어두운 주황
  else if (e == F_HAPPY)  halo = 0x10A2;   // 어두운 회색
  g_ui->fillEllipse(FACE_CX, FACE_CY + 4, 152, 118, halo);

  // 듣는 중이면 머리 둘레에 퍼져 나가는 링
  if (e == F_LISTEN) {
    for (int i = 0; i < 3; ++i) {
      int r = 104 + i * 10 + (int)((now / 12 + i * 20) % 20);
      g_ui->drawEllipse(FACE_CX, FACE_CY + 4, r, (int)(r * 0.8f), C_ACCENT);
      g_ui->drawEllipse(FACE_CX, FACE_CY + 4, r + 1, (int)((r + 1) * 0.8f), C_ACCENT);
    }
  }

  // 머리
  int hx = FACE_CX - FACE_W / 2;
  int hy = FACE_CY - FACE_H / 2;
  g_ui->fillRoundRect(hx, hy + 4, FACE_W, FACE_H, 46, C_HEAD_SH);
  g_ui->fillRoundRect(hx, hy, FACE_W, FACE_H, 46, C_HEAD);

  // 볼
  g_ui->fillEllipse(FACE_CX - 62, FACE_CY + 26, 15, 8, C_CHEEK);
  g_ui->fillEllipse(FACE_CX + 62, FACE_CY + 26, 15, 8, C_CHEEK);

  // 눈: 5초 근처에서 한 번 깜빡임 (듣는 중/생각 중에는 덜 깜빡)
  static uint32_t blinkAt = 0, blinkUntil = 0;
  if (blinkAt == 0) blinkAt = now + 3000;
  float open = 1.0f;
  if ((int32_t)(now - blinkAt) >= 0) {
    blinkUntil = now + 170;
    blinkAt = now + 2600 + (now % 4000);
  }
  if ((int32_t)(blinkUntil - now) > 0) open = 0.06f;

  if (e == F_HAPPY) {
    // ^ ^ 눈 (두꺼운 호)
    g_ui->drawArc(FACE_CX - 44, FACE_CY, 14, 21, 200, 340, C_EYE);
    g_ui->drawArc(FACE_CX + 44, FACE_CY, 14, 21, 200, 340, C_EYE);
  } else if (e == F_LISTEN) {
    drawEye(FACE_CX - 44, FACE_CY - 6, 1.0f, 0, C_EYE);
    drawEye(FACE_CX + 44, FACE_CY - 6, 1.0f, 0, C_EYE);
  } else if (e == F_SAD) {
    drawEye(FACE_CX - 44, FACE_CY - 2, 0.45f, 0, C_EYE);
    drawEye(FACE_CX + 44, FACE_CY - 2, 0.45f, 0, C_EYE);
  } else {
    int look = (int)(sinf(now / 1400.0f) * 4.0f);
    drawEye(FACE_CX - 44, FACE_CY - 6, open, look, C_EYE);
    drawEye(FACE_CX + 44, FACE_CY - 6, open, look, C_EYE);
  }

  // 생각 중 표시 (머리 위 점 3개)
  if (e == F_THINK) {
    for (int i = 0; i < 3; ++i) {
      int ph = (int)((now / 260) % 3);
      uint16_t c = (i == ph) ? C_FG : C_DIM;
      g_ui->fillCircle(FACE_CX + 62 + i * 14, hy - 12, 4, c);
    }
  }

  // 입
  drawMouth(e, FACE_CX, FACE_CY + 44);

  // 상단: 이름 / 페이지 점 / 배터리
  putText("StackChan", 10, 4, C_DIM, &fonts::efontKR_10);
  for (int i = 0; i < 3; ++i) {
    g_ui->fillCircle(W / 2 - 14 + i * 14, 12, 3, (i == g_page) ? C_ACCENT : C_PANEL2);
  }
  int lv = M5.Power.getBatteryLevel();
  if (lv >= 0) {
    char b[8];
    snprintf(b, sizeof(b), "%d%%", lv);
    putText(b, W - 34, 4, C_DIM, &fonts::efontKR_10, top_right);
    // 배터리 아이콘
    g_ui->drawRect(W - 28, 5, 20, 10, C_DIM);
    g_ui->fillRect(W - 8, 8, 2, 4, C_DIM);
    uint16_t c = (lv > 50) ? C_OK : (lv > 20 ? C_WARN : C_BAD);
    g_ui->fillRect(W - 26, 7, (18 * lv) / 100, 6, c);
  }

  // 하단 상태 패널: 지금 무슨 일을 하는지 / 짧은 답변
  const int py = 176, ph = 40;
  g_ui->fillRoundRect(8, py, W - 16, ph, 10, C_PANEL);

  String line1, line2;
  uint16_t c1 = C_FG;
  bool answerText = false;
  switch (g_gem.state) {
    case G_WARMUP:
      line1 = "마이크 준비 중…";
      c1 = C_DIM;
      break;
    case G_REC: {
      char b[48];
      snprintf(b, sizeof(b), "듣는 중…  %.1f / %d초", g_gem.samples / (float)GEM_SR, GEMINI_RECORD_SEC);
      line1 = b;
      c1 = C_ACCENT;
      break;
    }
    case G_SEND:
      line1 = "생각 중…";
      line2 = "Gemini 에 묻는 중";
      c1 = C_ACCENT;
      break;
    case G_TTS:
      line1 = g_gem.text;
      line2 = "음성 준비 중…";
      answerText = true;
      break;
    case G_SPEAK:
      line1 = g_gem.text;
      line2 = "말하는 중 · 톡 = 멈춤";
      answerText = true;
      break;
    case G_ANSWER:
      line1 = g_gem.text;
      line2 = "톡: 다시 묻기 · 넘기면 전문";
      answerText = true;
      break;
    case G_ERROR:
      line1 = g_gem.err;
      line2 = "톡: 다시 시도";
      c1 = C_BAD;
      break;
    default:
      if (!hasApiKey()) {
        line1 = "GEMINI_API_KEY 가 없습니다";
        line2 = "include/stackchan_config.h 확인";
        c1 = C_WARN;
      } else if (g_data.valid) {
        char b[64];
        snprintf(b, sizeof(b), "%s %d도 · 톡 눌러 말하기",
                 g_data.city.length() ? g_data.city.c_str() : "",
                 (int)lroundf(g_data.temp));
        line1 = b;
        line2 = "좌우로 넘기면 대시보드";
        c1 = C_DIM;
      } else {
        line1 = "톡 눌러 말하기";
        line2 = "좌우로 넘기면 대시보드";
      }
      break;
  }

  std::vector<String> lines;
  wrapText(line1, W - 32, &fonts::efontKR_12, lines);
  if (answerText) {
    // 답변은 두 줄까지 패널에 그대로 보여 준다 (그 사이엔 얼굴이 계속 움직인다)
    int ty = py + 2;
    for (size_t i = 0; i < lines.size() && i < 2; ++i, ty += 13) {
      putText(lines[i].c_str(), 16, ty, c1, &fonts::efontKR_12);
    }
    if (line2.length()) putText(line2.c_str(), 16, py + 29, C_DIM, &fonts::efontKR_10);
  } else {
    int y = py + (line2.length() ? 4 : 9);
    if (!lines.empty()) putText(lines[0].c_str(), 16, y, c1, &fonts::efontKR_12);
    if (line2.length()) {
      putText(line2.c_str(), 16, py + 22, C_DIM, &fonts::efontKR_10);
    }
  }

  // 듣는 중: 녹음 진행 막대 + 소리 크기 막대 (머리가 아니라 패널 안에 그린다)
  if (g_gem.state == G_REC) {
    const int bx = 16, bw = W - 32;

    int prog = (int)((uint64_t)g_gem.samples * bw / maxSamplesNow());
    if (prog > bw) prog = bw;
    g_ui->fillRoundRect(bx, py + 24, bw, 5, 2, C_PANEL2);
    if (prog > 2) g_ui->fillRoundRect(bx, py + 24, prog, 5, 2, C_ACCENT);

    int lv = (int)(g_micLevel * bw);
    if (lv > bw) lv = bw;
    g_ui->fillRoundRect(bx, py + 31, bw, 4, 2, C_PANEL2);
    if (lv > 2) g_ui->fillRoundRect(bx, py + 31, lv, 4, 2, C_OK);
  }

  // 안내 (아주 아래)
  putText("톡: 말하기 / 멈춤      길게: Wi-Fi 설정", W / 2, H - 15, C_DIM, &fonts::efontKR_10,
          middle_center);
}

// ---------------------------------------------------------------------------
//  대시보드 (status.json)
// ---------------------------------------------------------------------------
static void drawHeader(const char* title) {
  g_ui->fillRect(0, 0, W, HEADER_H, C_PANEL);
  putText(title, 8, 4, C_ACCENT, &fonts::efontKR_16_b);

  char pg[12];
  snprintf(pg, sizeof(pg), "%d/3", g_page + 1);
  putText(pg, W - 62, 6, C_DIM, &fonts::efontKR_10, top_right);

  int lv = M5.Power.getBatteryLevel();
  if (lv >= 0) {
    char b[8];
    snprintf(b, sizeof(b), "%d%%", lv);
    putText(b, W - 34, 6, C_DIM, &fonts::efontKR_10, top_right);
    g_ui->drawRect(W - 28, 7, 20, 10, C_DIM);
    g_ui->fillRect(W - 8, 10, 2, 4, C_DIM);
    uint16_t c = (lv > 50) ? C_OK : (lv > 20 ? C_WARN : C_BAD);
    g_ui->fillRect(W - 26, 9, (18 * lv) / 100, 6, c);
  }
}

static void drawWeatherCard(int x, int y, int w, int h) {
  g_ui->fillRoundRect(x, y, w, h, 10, C_PANEL);

  if (!g_data.valid) {
    putText(g_data.error.length() ? g_data.error.c_str() : "status.json 없음", x + 8, y + 8, C_BAD,
            &fonts::efontKR_10);
    putText("톡: 다시 받기", x + 8, y + 26, C_DIM, &fonts::efontKR_10);
    return;
  }

  putText(g_data.city.length() ? g_data.city.c_str() : "—", x + 8, y + 6, C_FG,
          &fonts::efontKR_16);

  char temp[16];
  snprintf(temp, sizeof(temp), "%d°", (int)lroundf(g_data.temp));
  putText(temp, x + w - 8, y + 2, C_ACCENT, &fonts::efontKR_24_b, top_right);

  putText(g_data.condition.length() ? g_data.condition.c_str() : "—", x + 8, y + 32, C_FG,
          &fonts::efontKR_12);

  char hl[40];
  snprintf(hl, sizeof(hl), "최고 %d° 최저 %d°", (int)lroundf(g_data.high), (int)lroundf(g_data.low));
  putText(hl, x + 8, y + 50, C_DIM, &fonts::efontKR_10);

  char env[52];
  if (g_data.air.length())
    snprintf(env, sizeof(env), "습도 %d%% · 먼지 %s", g_data.humidity, g_data.air.c_str());
  else
    snprintf(env, sizeof(env), "습도 %d%%", g_data.humidity);
  putText(env, x + 8, y + 66, C_DIM, &fonts::efontKR_10);
}

static void drawNoteCard(int x, int y, int w, int h) {
  g_ui->fillRoundRect(x, y, w, h, 10, C_PANEL);
  putText("메모", x + 8, y + 5, C_DIM, &fonts::efontKR_10);

  std::vector<String> lines;
  String body = g_data.note.length() ? g_data.note : "status.json 의 note 를 채워 주세요";
  wrapText(body, w - 16, &fonts::efontKR_10, lines);
  int ty = y + 20;
  for (size_t i = 0; i < lines.size() && ty < y + h - 12; ++i, ty += 12) {
    putText(lines[i].c_str(), x + 8, ty, C_FG, &fonts::efontKR_10);
  }
}

static void drawMarketCard(int x, int y, int w, int h) {
  g_ui->fillRoundRect(x, y, w, h, 10, C_PANEL);
  if (g_data.marketCount == 0) {
    putText("시세 정보 없음", x + w / 2, y + h / 2, C_DIM, &fonts::efontKR_12, middle_center);
    return;
  }

  int n = g_data.marketCount;
  int rowH = (h - 8) / n;
  int ry = y + 4;
  for (int i = 0; i < n; ++i, ry += rowH) {
    const MarketRow& m = g_data.markets[i];
    uint16_t col = (m.dir > 0) ? C_UP : (m.dir < 0 ? C_DOWN : C_DIM);
    if (i) g_ui->drawFastHLine(x + 8, ry - 1, w - 16, C_PANEL2);
    putText(m.name.c_str(), x + 8, ry + 2, C_FG, &fonts::efontKR_12);
    putText(m.price.c_str(), x + w - 8, ry + 18, C_FG, &fonts::efontKR_16_b, top_right);
    putText(m.change.c_str(), x + w - 8, ry + 4, col, &fonts::efontKR_10, top_right);
  }
}

static void drawDashPage() {
  g_ui->fillRect(0, 0, W, H, C_BG);
  drawHeader("대시보드");

  drawWeatherCard(6, HEADER_H + 6, 150, 84);
  drawNoteCard(6, HEADER_H + 96, 150, 92);
  drawMarketCard(162, HEADER_H + 6, 152, 182);

  String ft = g_data.updated.length() ? (g_data.updated + " 기준") : "status.json";
  putText(ft.c_str(), 8, H - 16, C_DIM, &fonts::efontKR_10);
  putText("톡: 새로고침", W - 8, H - 16, C_DIM, &fonts::efontKR_10, top_right);
}

// ---------------------------------------------------------------------------
//  답변 페이지 (긴 답변 전문)
// ---------------------------------------------------------------------------
static void drawAnswerPage() {
  g_ui->fillRect(0, 0, W, H, C_BG);
  drawHeader("답변");

  const int x = 10, maxW = W - 20;
  const int top = HEADER_H + 6, bottom = H - FOOTER_H - 4;
  const int lineH = 20;

  if (g_gem.state == G_IDLE || (!g_gem.text.length() && g_gem.state != G_ERROR)) {
    putText("아직 답변이 없습니다", W / 2, H / 2 - 10, C_DIM, &fonts::efontKR_16, middle_center);
    putText("얼굴 페이지에서 톡 눌러 말해 보세요", W / 2, H / 2 + 16, C_DIM, &fonts::efontKR_10,
            middle_center);
  } else if (g_gem.state == G_ERROR) {
    std::vector<String> lines;
    wrapText(g_gem.err, maxW, &fonts::efontKR_12, lines);
    int y = top + 4;
    for (size_t i = 0; i < lines.size() && y < bottom; ++i, y += 16) {
      putText(lines[i].c_str(), x, y, C_BAD, &fonts::efontKR_12);
    }
    putText("톡: 다시 시도", 10, H - 16, C_DIM, &fonts::efontKR_10);
  } else {
    std::vector<String> lines;
    wrapText(g_gem.text, maxW, &fonts::efontKR_14, lines);
    int perPage = (bottom - top) / lineH;
    if (perPage < 1) perPage = 1;
    int pages = ((int)lines.size() + perPage - 1) / perPage;

    if (pages > 1 && millis() - g_gem.scrollAt > 3000) {
      g_gem.scrollAt = millis();
      g_gem.scroll = (g_gem.scroll + 1) % pages;
    }
    if (g_gem.scroll >= pages) g_gem.scroll = pages - 1;

    int start = g_gem.scroll * perPage;
    int y = top + 2;
    for (int i = start; i < (int)lines.size() && i < start + perPage; ++i, y += lineH) {
      putText(lines[i].c_str(), x, y, C_FG, &fonts::efontKR_14);
    }
    if (pages > 1) {
      char pg[12];
      snprintf(pg, sizeof(pg), "%d/%d", g_gem.scroll + 1, pages);
      putText(pg, W - 10, H - 16, C_DIM, &fonts::efontKR_10, top_right);
    }
  }

  const char* hint = "톡: 다시 듣기 · 좌우: 페이지";
  if (g_gem.state == G_TTS) hint = "음성 준비 중…";
  else if (g_gem.state == G_SPEAK) hint = "말하는 중 · 톡 = 멈춤";
  putText(hint, 10, H - 16, C_DIM, &fonts::efontKR_10);
}

// ---------------------------------------------------------------------------
//  그리기 (한 프레임)
// ---------------------------------------------------------------------------
static void draw() {
  g_ui->startWrite();
  g_frame++;

  switch (g_page) {
    case P_FACE:   drawFacePage();   break;
    case P_DASH:   drawDashPage();   break;
    default:       drawAnswerPage(); break;
  }

  uiEnd();
  g_lastDrawAt = millis();
  g_needDraw = false;
}

// ---------------------------------------------------------------------------
//  Gemini 무료 등급 음성 Q&A
// ---------------------------------------------------------------------------
static const char B64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t b64Encode(const uint8_t* src, size_t len, char* dst) {
  size_t o = 0, i = 0;
  for (; i + 2 < len; i += 3) {
    uint32_t v = ((uint32_t)src[i] << 16) | ((uint32_t)src[i + 1] << 8) | src[i + 2];
    dst[o++] = B64[(v >> 18) & 63];
    dst[o++] = B64[(v >> 12) & 63];
    dst[o++] = B64[(v >> 6) & 63];
    dst[o++] = B64[v & 63];
  }
  size_t rest = len - i;
  if (rest == 1) {
    uint32_t v = (uint32_t)src[i] << 16;
    dst[o++] = B64[(v >> 18) & 63];
    dst[o++] = B64[(v >> 12) & 63];
    dst[o++] = '=';
    dst[o++] = '=';
  } else if (rest == 2) {
    uint32_t v = ((uint32_t)src[i] << 16) | ((uint32_t)src[i + 1] << 8);
    dst[o++] = B64[(v >> 18) & 63];
    dst[o++] = B64[(v >> 12) & 63];
    dst[o++] = B64[(v >> 6) & 63];
    dst[o++] = '=';
  }
  dst[o] = '\0';
  return o;
}

static void w16(uint8_t* p, uint16_t v) { p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; }
static void w32(uint8_t* p, uint32_t v) {
  p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF; p[3] = (v >> 24) & 0xFF;
}

static void writeWavHeader(uint8_t* p, uint32_t dataBytes, uint32_t rate) {
  memcpy(p, "RIFF", 4);
  w32(p + 4, 36 + dataBytes);
  memcpy(p + 8, "WAVEfmt ", 8);
  w32(p + 16, 16);
  w16(p + 20, 1);
  w16(p + 22, 1);
  w32(p + 24, rate);
  w32(p + 28, rate * 2);
  w16(p + 32, 2);
  w16(p + 34, 16);
  memcpy(p + 36, "data", 4);
  w32(p + 40, dataBytes);
}

static size_t maxSamplesNow() { return GEM_SR * (size_t)GEMINI_RECORD_SEC; }

static bool gemAlloc() {
  if (g_micBuf && g_body) return true;

  const size_t maxSamples = maxSamplesNow();
  const size_t wavCap = 44 + maxSamples * 2;
  const size_t b64Cap = ((wavCap + 2) / 3) * 4 + 8;

  if (!g_micBuf) {
    g_micBuf = (int16_t*)heap_caps_malloc(wavCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_micBuf) g_micBuf = (int16_t*)heap_caps_malloc(wavCap, MALLOC_CAP_8BIT);
  }
  if (!g_body) {
    g_bodyCap = 512 + b64Cap + 128;
    g_body = (char*)heap_caps_malloc(g_bodyCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_body) g_body = (char*)heap_caps_malloc(g_bodyCap, MALLOC_CAP_8BIT);
  }
  return g_micBuf && g_body;
}

static void gemFail(const String& msg) {
  g_gem.state = G_ERROR;
  g_gem.err = msg;
  g_needDraw = true;
  bodyReact(G_ERROR);
  setTone(LED_ERROR);
}

#if CHIME_ENABLED
static void chime(bool start) {
  M5.Speaker.begin();
  M5.Speaker.setVolume(110);
  if (start) {
    M5.Speaker.tone(880, 80);
    delay(110);
    M5.Speaker.tone(1320, 90);
  } else {
    M5.Speaker.tone(660, 110);
  }
  delay(140);
  M5.Speaker.stop();
  M5.Speaker.end();
  delay(40);
}
#else
static void chime(bool) {}
#endif

static void gemStart() {
  if (!gemAlloc()) { gemFail("PSRAM 할당 실패"); return; }
  if (!hasApiKey()) { gemFail("GEMINI_API_KEY 없음\ninclude/stackchan_config.h"); return; }
  if (!wifiConnect()) { gemFail("Wi-Fi 연결 실패"); return; }

  // 스피커와 마이크가 같은 I2S 를 쓰므로 스피커를 내린 뒤 마이크를 올린다
  M5.Speaker.stop();
  M5.Speaker.end();
#if GEMINI_TTS_ENABLED
  if (g_ttsPcm) { gemTtsFreePcm(); g_envOk = false; }
#endif
  chime(true);
  delay(30);

  if (!M5.Mic.begin() || !M5.Mic.isEnabled()) {
    gemFail("마이크 시작 실패");
    return;
  }

  g_gem.samples = 0;
  g_gem.state = G_WARMUP;
  g_gem.t0 = millis();
  g_micLevel = 0;
  bodyReact(G_WARMUP);
  setTone(LED_LISTEN);
  g_needDraw = true;
  draw();
}

static void gemStopRec() {
  uint32_t t0 = millis();
  while (M5.Mic.isRecording() && millis() - t0 < 3000) delay(10);
  M5.Mic.end();
  chime(false);

  if (g_gem.samples < GEM_SR / 2) {
    gemFail("녹음이 너무 짧습니다");
    return;
  }
  g_gem.state = G_SEND;
  bodyReact(G_SEND);
  setTone(LED_THINK);
  g_needDraw = true;
  draw();
}

static void gemSend() {
  const size_t pcmBytes = g_gem.samples * 2;
  writeWavHeader((uint8_t*)g_micBuf, (uint32_t)pcmBytes, GEM_SR);
  const size_t wavLen = 44 + pcmBytes;

  const char* head =
      "{\"contents\":[{\"parts\":[{\"text\":\"" GEMINI_PROMPT "\"},"
      "{\"inline_data\":{\"mime_type\":\"audio/wav\",\"data\":\"";
  const char* tail = "\"}}]}],\"generationConfig\":{\"maxOutputTokens\":512}}";

  size_t headLen = strlen(head);
  if (headLen + 16 > g_bodyCap) { gemFail("요청 준비 실패"); return; }
  memcpy(g_body, head, headLen);

  size_t b64Len = b64Encode((const uint8_t*)g_micBuf, wavLen, g_body + headLen);
  size_t tailLen = strlen(tail);
  memcpy(g_body + headLen + b64Len, tail, tailLen);
  const size_t bodyLen = headLen + b64Len + tailLen;

  char url[256];
  snprintf(url, sizeof(url),
           "https://generativelanguage.googleapis.com/v1beta/models/%s:generateContent?key=%s",
           GEMINI_MODEL, GEMINI_API_KEY);

  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(15);

  HTTPClient http;
  http.setConnectTimeout(10000);
  http.setTimeout(45000);
  http.setUserAgent("StackChan-Monitor/1.0");

  if (!http.begin(client, url)) { gemFail("요청 생성 실패"); return; }
  http.addHeader("Content-Type", "application/json");

  int code = http.POST((uint8_t*)g_body, bodyLen);
  String resp;
  if (code > 0) resp = http.getString();
  http.end();
  client.stop();

  if (code != 200) {
    String msg = "HTTP " + String(code);
    if (code == 429) msg += " (무료 한도)";
    else if (code == 400) msg += " (요청 형식)";
    else if (code == 403) msg += " (키/권한)";
    JsonDocument errDoc;
    if (!deserializeJson(errDoc, resp)) {
      const char* m = errDoc["error"]["message"] | "";
      if (strlen(m) > 0) { msg += "\n"; msg += m; }
    }
    gemFail(msg);
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, resp)) { gemFail("응답 해석 실패"); return; }

  String out;
  JsonArray parts = doc["candidates"][0]["content"]["parts"];
  for (JsonVariant p : parts) {
    if (p["thought"] == true) continue;
    const char* t = p["text"] | "";
    if (t && *t) out += t;
  }
  out.trim();
  if (!out.length()) {
    const char* fr = doc["candidates"][0]["finishReason"] | "";
    gemFail(String("빈 응답 ") + fr);
    return;
  }

  g_gem.text = out;
  g_gem.state = G_ANSWER;
  g_gem.scroll = 0;
  g_gem.scrollAt = millis();

  // 답변이 짧으면 얼굴 페이지에 그대로 두고(입 움직임을 볼 수 있게),
  // 두 줄을 넘으면 답변 전문 페이지로 넘어간다.
  {
    std::vector<String> measure;
    wrapText(out, W - 32, &fonts::efontKR_12, measure);
    if (measure.size() > 2) g_page = P_ANSWER;
  }

  bodyReact(G_ANSWER);
  setTone(LED_SPEAK);
  g_needDraw = true;
  draw();

#if GEMINI_TTS_ENABLED
  g_gem.state = G_TTS;
  g_needDraw = true;
  draw();
  if (!gemTtsFetch()) {
    Serial.println("[tts] 음성 생략 — 텍스트 전용으로 계속");
    g_gem.state = G_ANSWER;
    setTone(LED_IDLE);
    g_needDraw = true;
  }
#endif
}

// ---------------------------------------------------------------------------
//  스피커 음성 출력 (Gemini TTS)
// ---------------------------------------------------------------------------
#if GEMINI_TTS_ENABLED
static constexpr size_t GEM_TTS_MAX_RESP = 3UL * 1024UL * 1024UL;

static void* psAlloc(size_t n) {
  void* p = ps_malloc(n);
  if (!p) p = heap_caps_malloc(n, MALLOC_CAP_8BIT);
  return p;
}

static void gemTtsFreePcm() {
  if (g_ttsPcm) { free(g_ttsPcm); g_ttsPcm = nullptr; }
  g_envOk = false;
}

static void gemTtsFreeResp() {
  if (g_ttsResp) { free(g_ttsResp); g_ttsResp = nullptr; g_ttsRespCap = 0; }
}

static int b64Value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static size_t b64Decode(const char* src, uint8_t* dst, size_t dstCap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t o = 0;
  for (const char* p = src; *p; ++p) {
    if (*p == '=') break;
    int v = b64Value(*p);
    if (v < 0) continue;
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (o >= dstCap) return 0;
      dst[o++] = (uint8_t)((acc >> bits) & 0xFF);
    }
  }
  return o;
}

static uint32_t ttsRateFromMime(const char* mime) {
  if (!mime) return GEMINI_TTS_SR;
  const char* r = strstr(mime, "rate=");
  if (!r) return GEMINI_TTS_SR;
  long v = strtol(r + 5, nullptr, 10);
  if (v < 8000 || v > 48000) return GEMINI_TTS_SR;
  return (uint32_t)v;
}

// 말하는 동안 입 모양에 쓸 파형 요약 (48칸)
static void buildEnvelope(const int16_t* pcm, size_t samples) {
  g_envOk = false;
  if (!pcm || samples < 48) return;
  const int N = 48;
  size_t per = samples / N;
  if (per < 8) return;
  uint32_t peak = 1;
  for (int i = 0; i < N; ++i) {
    const int16_t* p = pcm + (size_t)i * per;
    uint32_t acc = 0;
    uint32_t cnt = 0;
    for (size_t j = 0; j < per; j += 8) {
      int v = p[j];
      acc += (uint32_t)(v < 0 ? -v : v);
      ++cnt;
    }
    uint32_t v = cnt ? acc / cnt : 0;
    if (v > 255) v = 255;
    g_env[i] = (uint8_t)v;
    if (v > peak) peak = v;
  }
  for (int i = 0; i < N; ++i) g_env[i] = (uint8_t)((uint32_t)g_env[i] * 255 / peak);
  g_envOk = true;
}

static bool gemSpeakStart(int16_t* pcm, size_t samples, uint32_t rate);

class TtsSink : public Stream {
 public:
  TtsSink(char* buf, size_t cap) : _buf(buf), _cap(cap) {}
  size_t length() const { return _len; }
  bool   truncated() const { return _cut; }

  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t len) override {
    size_t room = (_cap > _len) ? (_cap - _len) : 0;
    size_t n = (len < room) ? len : room;
    if (n) { memcpy(_buf + _len, data, n); _len += n; }
    if (n < len) _cut = true;
    return len;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}

 private:
  char*  _buf;
  size_t _cap;
  size_t _len = 0;
  bool   _cut = false;
};

static bool gemTtsFetch() {
  if (!g_gem.text.length()) return false;
  if (!g_body || !g_bodyCap) return false;
  if (!hasApiKey()) return false;

  if (M5.Mic.isEnabled()) { M5.Mic.end(); delay(30); }

  JsonDocument req;
  req["contents"][0]["parts"][0]["text"] = g_gem.text;
  JsonObject gen = req["generationConfig"].to<JsonObject>();
  JsonArray mods = gen["responseModalities"].to<JsonArray>();
  mods.add("AUDIO");
  gen["speechConfig"]["voiceConfig"]["prebuiltVoiceConfig"]["voiceName"] = GEMINI_TTS_VOICE;
  size_t bodyLen = serializeJson(req, g_body, g_bodyCap);
  if (!bodyLen || bodyLen >= g_bodyCap) {
    Serial.println("[tts] 요청 본문 생성 실패");
    return false;
  }

  char url[256];
  snprintf(url, sizeof(url),
           "https://generativelanguage.googleapis.com/v1beta/models/%s:generateContent?key=%s",
           GEMINI_TTS_MODEL, GEMINI_API_KEY);

  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(15);

  HTTPClient http;
  http.setConnectTimeout(10000);
  http.setTimeout(45000);
  http.setUserAgent("StackChan-Monitor/1.0");

  if (!http.begin(client, url)) {
    Serial.println("[tts] 요청 생성 실패");
    return false;
  }
  http.addHeader("Content-Type", "application/json");

  int code = http.POST((uint8_t*)g_body, bodyLen);
  if (code != 200) {
    Serial.printf("[tts] HTTP %d — 텍스트만 표시\n", code);
    http.end();
    client.stop();
    return false;
  }

  int clen = http.getSize();
  size_t cap = (clen > 0) ? (size_t)clen + 1 : GEM_TTS_MAX_RESP;
  if (cap > GEM_TTS_MAX_RESP) {
    Serial.printf("[tts] 응답이 너무 큼 (%d bytes)\n", clen);
    http.end();
    client.stop();
    return false;
  }

  gemTtsFreeResp();
  g_ttsResp = (char*)psAlloc(cap);
  if (!g_ttsResp) {
    Serial.println("[tts] PSRAM 할당 실패 (응답)");
    http.end();
    client.stop();
    return false;
  }
  g_ttsRespCap = cap;

  TtsSink sink(g_ttsResp, cap - 1);
  int wret = http.writeToStream(&sink);
  size_t got = sink.length();
  g_ttsResp[got] = '\0';
  http.end();
  client.stop();

  if (wret < 0 || sink.truncated() || got == 0) {
    Serial.printf("[tts] 응답 수신 실패 (wret %d, %u bytes)\n", wret, (unsigned)got);
    gemTtsFreeResp();
    return false;
  }

  const char* b64 = nullptr;
  const char* mime = nullptr;
  JsonDocument doc;
  DeserializationError jerr = deserializeJson(doc, g_ttsResp, got);
  if (jerr) {
    Serial.printf("[tts] 응답 해석 실패: %s\n", jerr.c_str());
  } else {
    JsonArray parts = doc["candidates"][0]["content"]["parts"];
    for (JsonVariant p : parts) {
      const char* d = p["inlineData"]["data"] | "";
      const char* m = p["inlineData"]["mimeType"] | "";
      if (!*d) {
        d = p["inline_data"]["data"] | "";
        m = p["inline_data"]["mime_type"] | "";
      }
      if (*d) { b64 = d; mime = m; break; }
    }
    if (!b64) {
      const char* em = doc["error"]["message"] | "";
      const char* fr = doc["candidates"][0]["finishReason"] | "";
      if (*em)      Serial.printf("[tts] API 오류: %s\n", em);
      else if (*fr) Serial.printf("[tts] 오디오 없음 (finishReason %s)\n", fr);
      else          Serial.println("[tts] 응답에 inlineData 없음");
    }
  }

  size_t b64Len = b64 ? strlen(b64) : 0;
  uint8_t* raw = nullptr;
  size_t rawLen = 0;
  uint32_t rate = ttsRateFromMime(mime);
  if (b64Len >= 8) {
    size_t pcmCap = b64Len / 4 * 3 + 4;
    raw = (uint8_t*)psAlloc(pcmCap);
    if (raw) {
      rawLen = b64Decode(b64, raw, pcmCap);
      if (rawLen > 44 && memcmp(raw, "RIFF", 4) == 0) {
        memmove(raw, raw + 44, rawLen - 44);
        rawLen -= 44;
      }
      rawLen &= ~(size_t)1;
      if (rawLen < 2) { free(raw); raw = nullptr; rawLen = 0; }
    } else {
      Serial.println("[tts] PSRAM 할당 실패 (PCM)");
    }
  }
  gemTtsFreeResp();

  if (!raw) return false;
  return gemSpeakStart((int16_t*)raw, rawLen / 2, rate);
}

static bool gemSpeakStart(int16_t* pcm, size_t samples, uint32_t rate) {
  g_ttsPcm = pcm;
  g_ttsRate = rate ? rate : GEMINI_TTS_SR;
  buildEnvelope(g_ttsPcm, samples);

  if (!M5.Speaker.begin()) {
    Serial.println("[tts] 스피커 시작 실패");
    gemTtsFreePcm();
    return false;
  }
  delay(300);
  M5.Speaker.setVolume((uint8_t)SPEAKER_VOLUME);

  if (!M5.Speaker.playRaw(g_ttsPcm, samples, g_ttsRate, false)) {
    Serial.println("[tts] 재생 큐 실패");
    M5.Speaker.end();
    gemTtsFreePcm();
    return false;
  }

  g_gem.speakAt = millis();
  g_gem.speakMs = (uint32_t)((uint64_t)samples * 1000ULL / g_ttsRate) + 4000;
  g_gem.state = G_SPEAK;
  setTone(LED_SPEAK);
  g_needDraw = true;
  Serial.printf("[tts] 재생 %u samples @ %uHz\n", (unsigned)samples, (unsigned)g_ttsRate);
  return true;
}
#else
static bool gemTtsFetch() { return false; }
#endif  // GEMINI_TTS_ENABLED

static void gemStopSpeak() {
  M5.Speaker.stop();
  M5.Speaker.end();
#if GEMINI_TTS_ENABLED
  gemTtsFreePcm();
#endif
  if (g_gem.state == G_SPEAK || g_gem.state == G_TTS) {
    g_gem.state = G_ANSWER;
    setTone(LED_IDLE);
    g_needDraw = true;
  }
}

static void gemTick() {
  switch (g_gem.state) {
    case G_WARMUP:
      if (millis() - g_gem.t0 >= GEMINI_MIC_WARMUP_MS) {
        g_gem.state = G_REC;
        g_gem.t0 = millis();
        g_recNextAt = millis();
        g_needDraw = true;
      }
      break;

    case G_REC: {
      const size_t maxS = maxSamplesNow();
      // 한 덩어리(100ms)가 마이크 태스크에서 다 채워진 뒤에 다음 덩어리를 넣는다.
      // (같은 버퍼를 덮어써서 녹음이 깨지는 것을 막는다)
      if (g_gem.samples < maxS && (int32_t)(millis() - g_recNextAt) >= 0) {
        size_t chunk = maxS - g_gem.samples;
        if (chunk > 1600) chunk = 1600;                 // 100ms
        int16_t* dst = (int16_t*)((uint8_t*)g_micBuf + 44) + g_gem.samples;
        if (M5.Mic.record(dst, chunk, GEM_SR)) {
          // 바로 앞 덩어리는 이제 다 채워졌으니 그걸로 소리 크기를 잰다
          // (방금 큐에 넣은 버퍼를 읽으면 아직 채우는 중이라 값이 틀린다)
          if (g_lastChunk) {
            uint32_t peak = 0;
            for (size_t i = 0; i < g_lastLen; i += 4) {
              int v = g_lastChunk[i];
              uint32_t a = (uint32_t)(v < 0 ? -v : v);
              if (a > peak) peak = a;
            }
            float lv = peak / 8000.0f;
            if (lv > 1.0f) lv = 1.0f;
            g_micLevel = g_micLevel * 0.7f + lv * 0.3f;
            g_lastChunk = nullptr;
          }
          g_lastChunk = dst;
          g_lastLen = chunk;
          g_recNextAt = millis() + (uint32_t)(chunk * 1000 / GEM_SR);
          g_gem.samples += chunk;
        }
      }
      if (g_gem.samples >= maxS) gemStopRec();
      break;
    }

    case G_SEND:
      gemSend();      // 블로킹. 끝나면 G_ANSWER / G_ERROR 로 바뀐다
      draw();
      break;

    case G_ANSWER:
      if (g_needDraw) draw();
      break;

    case G_SPEAK:
      if (!M5.Speaker.isPlaying() || millis() - g_gem.speakAt > g_gem.speakMs) {
        gemStopSpeak();
        draw();
      }
      break;

    default:
      break;
  }
}

// ---------------------------------------------------------------------------
//  터치 — 톡 / 좌우 넘기기 / 3초 길게
// ---------------------------------------------------------------------------
static uint32_t g_touchAt = 0;
static int      g_touchX = 0, g_touchY = 0;
static bool     g_touchMoved = false;
static bool     g_touchHeld = false;
static uint32_t g_holdDrawAt = 0;

static void onTap() {
  switch (g_page) {
    case P_FACE:
      if (g_gem.state == G_SPEAK || g_gem.state == G_TTS) { gemStopSpeak(); draw(); }
      else if (g_gem.state == G_REC) { gemStopRec(); draw(); }
      else if (g_gem.state == G_IDLE || g_gem.state == G_ANSWER || g_gem.state == G_ERROR) {
        g_page = P_FACE;
        gemStart();
      }
      break;

    case P_DASH:
      if (g_gem.state == G_IDLE || g_gem.state == G_ANSWER || g_gem.state == G_ERROR) {
        g_needDraw = true;      // 다음 loop 에서 새로고침
        g_nextFetchAt = 0;
      }
      break;

    default: {
      // 답변 페이지: 다시 읽어 준다
#if GEMINI_TTS_ENABLED
      if (g_gem.text.length() && g_gem.state != G_REC && g_gem.state != G_SEND) {
        gemStopSpeak();
        if (!gemTtsFetch()) { g_gem.state = G_ANSWER; g_needDraw = true; draw(); }
      }
#endif
      break;
    }
  }
}

static void handleTouch() {
  auto t = M5.Touch.getDetail();
  const uint32_t now = millis();

  if (t.wasPressed()) {
    g_touchAt = now;
    g_touchX = t.x;
    g_touchY = t.y;
    g_touchMoved = false;
    g_touchHeld = false;
  }

  if (t.isPressed()) {
    if (abs(t.x - g_touchX) > 14 || abs(t.y - g_touchY) > 14) g_touchMoved = true;

    // 3초 길게 = Wi-Fi 설정. 진행 막대를 보여 준다.
    uint32_t held = now - g_touchAt;
    if (!g_touchMoved && held > 1200 && now - g_holdDrawAt > 120) {
      g_holdDrawAt = now;
      g_ui->startWrite();
      g_ui->fillRect(W / 2 - 60, H - 34, 120, 6, C_PANEL);
      int p = (int)((uint64_t)(held - 1200) * 120 / 1800);
      if (p > 120) p = 120;
      g_ui->fillRect(W / 2 - 60, H - 34, p, 6, C_ACCENT);
      uiEnd();
    }
    if (!g_touchHeld && !g_touchMoved && held >= 3000) {
      g_touchHeld = true;
      if (g_gem.state == G_IDLE || g_gem.state == G_ANSWER || g_gem.state == G_ERROR) {
        enterApSetup();
      }
    }
    return;
  }

  if (t.wasReleased()) {
    uint32_t held = now - g_touchAt;
    int dx = t.x - g_touchX;
    int dy = t.y - g_touchY;

    if (g_touchHeld) { g_touchHeld = false; g_needDraw = true; return; }

    if (abs(dx) > 60 && abs(dx) > abs(dy) * 2) {
      // 좌우로 넘기기: 왼쪽으로 밀면 다음 페이지
      if (dx < 0) g_page = (g_page + 1) % 3;
      else        g_page = (g_page + 2) % 3;
      g_needDraw = true;
      draw();
      return;
    }

    if (held < 900 && !g_touchMoved) {
      onTap();
    }
    g_needDraw = true;
  }
}

// ---------------------------------------------------------------------------
//  setup / loop
// ---------------------------------------------------------------------------
void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  Serial.begin(115200);

  M5.Display.setRotation(DISPLAY_ROTATION);
  // 회전 값이 기기/펌웨어에 따라 다르게 먹는 경우가 있어, 320x240 가로가 될 때까지 맞춘다
  if (M5.Display.width() != W || M5.Display.height() != H) {
    for (int r = 0; r < 4; ++r) {
      M5.Display.setRotation(r);
      if (M5.Display.width() == W && M5.Display.height() == H) break;
    }
  }
  M5.Display.setBrightness(DISPLAY_BRIGHTNESS);
  M5.Display.fillScreen(C_BG);

  g_spr.setPsram(true);
  g_spr.setColorDepth(16);
  g_spriteOk = (g_spr.createSprite(W, H) != nullptr);
  g_ui = g_spriteOk ? (lgfx::LGFXBase*)&g_spr : (lgfx::LGFXBase*)&M5.Display;

  M5.Speaker.end();

  bootScreen("시작 중…");
  bodyInit();

  if (!resolveWifi() || !wifiConnect(WIFI_BOOT_TIMEOUT)) {
    g_data.error = "Wi-Fi 설정 필요";
    enterApSetup();          // 재시작 전까지 돌아오지 않는다
  }

  fetchStatus(true);
  g_nextFetchAt = millis() + STATUS_REFRESH_MS;

  setTone(LED_IDLE);
  g_idleAt = millis();
  draw();
}

void loop() {
  M5.update();
  handleTouch();
  gemTick();
  servoUpdate();

  // status.json 주기 갱신 (Gemini 작업 중에는 미룬다)
  if ((int32_t)(millis() - g_nextFetchAt) >= 0) {
    if (g_gem.state == G_IDLE || g_gem.state == G_ANSWER || g_gem.state == G_ERROR) {
      g_nextFetchAt = millis() + STATUS_REFRESH_MS;
      fetchStatus(false);
      g_needDraw = true;
    } else {
      g_nextFetchAt = millis() + 5000;
    }
  }

  // 애니메이션: 얼굴은 자주, 나머지는 느리게
  uint32_t interval = 800;
  if (g_page == P_FACE) {
    if (g_gem.state == G_REC)            interval = 70;
    else if (g_gem.state == G_SPEAK)     interval = 60;
    else if (g_gem.state == G_WARMUP ||
             g_gem.state == G_SEND ||
             g_gem.state == G_TTS)       interval = 120;
    else                                 interval = 120;   // 깜빡임을 놓치지 않게
  }

  if (g_needDraw || (millis() - g_lastDrawAt) > interval) {
    draw();
  }
  delay(8);
}
