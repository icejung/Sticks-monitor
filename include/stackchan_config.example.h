#pragma once
// ---------------------------------------------------------------------------
//  stackchan_config.example.h  —  StackChan 한글 펌웨어 설정
//
//  사용법:
//    1) 이 파일을 같은 폴더의 stackchan_config.h 로 복사한다.
//         cp include/stackchan_config.example.h include/stackchan_config.h
//         (Windows: copy include\stackchan_config.example.h include\stackchan_config.h)
//    2) GEMINI_API_KEY 를 채운다. (얼굴 페이지에서 말로 묻는 기능)
//    3) stackchan_config.h 는 .gitignore 에 들어 있어 GitHub에 올라가지 않는다.
//       (비밀번호·API 키를 절대 커밋하지 마세요)
//
//  이 파일은 StackChan 펌웨어(env:m5stack-stackchan)만 읽는다.
//  StickS3 용 설정은 include/config.h 이며 서로 섞이지 않는다.
// ---------------------------------------------------------------------------

// -------- Wi-Fi (2.4GHz만 지원) --------
// 권장: 휴대폰에서 설정한다. (아래는 예비 값 — 비워 두면 첫 부팅 때 설정 화면이 뜬다)
//   1) 기기를 켜면 Wi-Fi 가 없거나 연결에 실패할 때 AP "StackChan-Setup" 이 열린다.
//   2) 휴대폰 Wi-Fi 에서 StackChan-Setup 접속 → http://192.168.4.1
//   3) 주변 Wi-Fi 를 고르고 비밀번호를 넣으면 기기에 저장(NVS)되고 재시작한다.
//   나중에 바꿀 때는 화면을 3초 길게 누른다.
#define WIFI_SSID     ""
#define WIFI_PASSWORD ""

// -------- GitHub에 올린 status.json (대시보드 페이지) --------
#define STATUS_URL "https://raw.githubusercontent.com/icejung/Sticks-monitor/main/status.json"

// status.json 새로 받아오는 주기 (밀리초). 기본 5분.
#define STATUS_REFRESH_MS (5UL * 60UL * 1000UL)

// -------- 화면 (2.0" 320x240 가로) --------
// 1 = 가로(320x240), 3 = 가로(뒤집힘). 화면이 거꾸로 보이면 3으로 바꾼다.
#define DISPLAY_ROTATION 1
// 밝기 0~255 (배터리로 쓸 때는 120~150 권장)
#define DISPLAY_BRIGHTNESS 150

// -------- Gemini 무료 등급 음성 Q&A --------
// aistudio.google.com 에서 무료로 발급 (신용카드 등록 불필요, rate limit만 적용)
#define GEMINI_API_KEY "YOUR_GEMINI_API_KEY"

// 2026-12 기준 무료 등급에서 쓸 수 있는 Flash-Lite 모델 (오디오 입력 지원)
//   - gemini-3.5-flash-lite : 기본값
//   - gemini-3.8-flash      : 더 똑똑하지만 느리고 무료 한도가 빡빡함
#define GEMINI_MODEL "gemini-3.5-flash-lite"

// 한 번에 녹음하는 길이(초). 8초 = 16kHz/16bit 모노 약 256KB → 8MB PSRAM에 충분.
#define GEMINI_RECORD_SEC 8

// Gemini에 함께 보내는 지시문. 320x240 화면에 맞게 짧게 답하도록 한다.
#define GEMINI_PROMPT \
  "너는 책상 위에 있는 작은 로봇 '스택찬'이다. 첨부한 한국어 음성 질문을 듣고 한국어로 답해라. " \
  "조건: 2~3문장, 공백 포함 90자 이내, 목록기호나 마크다운 없이 평문으로, 인사말 없이 핵심만."

// 기능 끄기: 0으로 두면 Gemini 관련 코드를 빼고 컴파일 크기를 줄인다.
#define GEMINI_ENABLED 1

// -------- 답변 음성 출력 (Gemini TTS) --------
// 답변 텍스트를 Gemini TTS 로 합성해 스피커로 읽어 준다.
// 무료 미리보기 TTS 는 하루 한도가 매우 작다(약 10회). 실패해도 화면 텍스트는 그대로 남고
// 조용히 텍스트 전용으로 동작한다. 끄려면 0.
#define GEMINI_TTS_ENABLED 1

// 오디오 출력(responseModalities: ["AUDIO"])을 지원하는 TTS 모델.
#define GEMINI_TTS_MODEL "gemini-2.5-flash-preview-tts"

// 목소리 이름. Kore(한국어, 차분한 톤) 외에 Puck·Charon·Fenrir·Aoede 등이 있다.
#define GEMINI_TTS_VOICE "Kore"

// 스피커 볼륨 0~255.
#define SPEAKER_VOLUME 180

// TTS 기본 샘플레이트 (응답 mimeType 에 rate= 값이 있으면 그 값을 우선한다)
#define GEMINI_TTS_SR 24000

// 녹음 시작·끝 알림음 (0 = 끔)
#define CHIME_ENABLED 1

// -------- 몸(서보·LED) --------
// 고개 끄덕임/좌우 돌림. 0 = 움직이지 않음(모터 소리가 싫거나 문제가 있을 때).
// 서보 각도의 0점은 StackChan 공식 펌웨어의 기본값을 그대로 쓴다.
// (정면이 살짝 틀어져 보이면 아래 두 값을 ±수십 범위에서 조정한다)
#define SERVO_ENABLED 1
#define SERVO_YAW_CENTER   460   // 좌우(1번 서보) 0점 — 공식 기본 460
#define SERVO_PITCH_CENTER 620   // 위아래(2번 서보) 0점 — 공식 기본 620

// 몸통 아래 RGB LED 12개 (0 = 끔)
#define RGB_LED_ENABLED 1
