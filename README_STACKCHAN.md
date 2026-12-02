# StackChan 한글 펌웨어 (Gemini 무료 등급 음성 비서)

M5Stack **StackChan**(본체 = CoreS3) 한 대에 올리는 한글 펌웨어입니다.
얼굴이 표정으로 반응하고, **화면을 톡 눌러 말하면 Gemini 무료 등급이 한국어로 답하고,
같은 답을 스피커로 읽어 줍니다.** 두 번째 페이지는 GitHub `status.json` 대시보드(날씨·시세)입니다.

```
Page 1  얼굴      아이들 / 듣는 중 / 생각 중 / 말하는 중 표정 + 고개 끄덕임
                  아래 패널에 지금 하는 일·짧은 답변
Page 2  대시보드  status.json — 날씨 / 삼성전자 / XRP / KODEX   (5분마다 자동 갱신)
Page 3  답변      Gemini 답변 전문 (길면 3초마다 자동으로 넘겨 보여 줌)
```

- **한글 UI**: 화면의 모든 글자가 한글입니다(`efontKR` 내장 폰트). 320x240 가로 화면에 맞춰 새로 그렸습니다.
- **Gemini는 무료 등급**(신용카드 등록 불필요)만 사용합니다.
- **Wi-Fi 는 휴대폰에서 설정**합니다. `StackChan-Setup` 이라는 AP 가 열리고 `192.168.4.1` 에서 고르면 끝입니다.
  코드에 비밀번호를 넣고 다시 굽지 않습니다.
- 공개 저장소의 `status.json` 을 HTTPS로 그냥 읽으므로 **기기에 GitHub 토큰을 넣지 않습니다.**
- 스피커 음성(TTS)과 알림음은 **덤**입니다. 무료 한도 초과·오류가 나면 화면 텍스트만 남고 조용히 텍스트 전용으로 동작합니다.
- 고개 끄덕임·좌우 둘러보기와 몸통 LED 는 **끌 수 있습니다**(아래 7장).

> 이 브랜치(`stackchan`)는 StickS3 용 `main` 을 건드리지 않습니다.
> `main` 의 `src/main.cpp`(**StickS3** 미니 모니터)와 `status.json`, README 는 그대로이고,
> StackChan 펌웨어는 `src/stackchan/` 에 따로 들어 있습니다.

---

## 1. 준비물

| 준비물 | 비고 |
| --- | --- |
| M5Stack StackChan | 본체가 **CoreS3** (ESP32-S3 / 16MB Flash / 8MB PSRAM / 2.0" 320x240 터치 LCD) |
| USB-C **데이터** 케이블 | 충전 전용 케이블은 인식되지 않습니다 |
| VS Code + PlatformIO IDE | 또는 PlatformIO Core(`pio`) CLI |
| 2.4GHz Wi-Fi | ESP32-S3 은 5GHz 를 못 잡습니다 |
| Gemini API 키(무료) | 8장 참고. 얼굴 페이지에서 말로 묻는 기능에 필요 |

## 2. 내려받기 (stackchan 브랜치)

```bash
git clone https://github.com/icejung/Sticks-monitor.git
cd Sticks-monitor
git fetch origin
git checkout stackchan
```

이미 받아 둔 폴더가 있으면:

```bash
git fetch origin
git checkout stackchan
git pull
```

> `git branch` 로 현재 브랜치가 `stackchan` 인지 확인하세요. `main` 에서는 이 펌웨어가 빌드되지 않습니다
> (StickS3 펌웨어가 빌드됩니다).

## 3. 설정 파일 만들기

`include/stackchan_config.example.h` 를 복사해서 같은 폴더에 **`include/stackchan_config.h`** 를 만듭니다.

```bash
cp include/stackchan_config.example.h include/stackchan_config.h
# Windows PowerShell: copy include\stackchan_config.example.h include\stackchan_config.h
```

`include/stackchan_config.h` 에서 **`GEMINI_API_KEY` 하나만** 채우면 됩니다.

```c
#define GEMINI_API_KEY "AIza...에서 시작하는 키"
```

> **Wi-Fi 는 여기 적지 않아도 됩니다.** 4장처럼 휴대폰에서 설정합니다.
> `WIFI_SSID` / `WIFI_PASSWORD` 는 휴대폰 저장값이 없을 때만 쓰이는 예비 값입니다.

> `stackchan_config.h` 는 `.gitignore` 에 들어 있습니다. API 키(와 혹시 넣었다면 Wi-Fi 비밀번호)가
> GitHub 에 올라가지 않습니다. 절대 `stackchan_config.example.h` 에 실제 값을 적어 커밋하지 마세요.

### 주요 설정 항목

| 매크로 | 기본값 | 설명 |
| --- | --- | --- |
| `WIFI_SSID` / `WIFI_PASSWORD` | 비어 있음 | **예비 값.** 보통은 휴대폰에서 설정(4장) |
| `STATUS_URL` | 이 저장소 `main` 의 `status.json` | 다른 곳에 두면 주소만 바꾼다 |
| `STATUS_REFRESH_MS` | 300000 (5분) | 새로 받는 주기 |
| `DISPLAY_ROTATION` | 1 | 화면이 거꾸로 보이면 3으로 |
| `DISPLAY_BRIGHTNESS` | 150 | 0~255 (배터리 사용 시 120~150 권장) |
| `GEMINI_MODEL` | `gemini-3.5-flash-lite` | 무료 등급 모델명 |
| `GEMINI_RECORD_SEC` | 8 | 한 번에 녹음하는 길이(초) |
| `GEMINI_ENABLED` | 1 | 0이면 Gemini 기능을 빼고 컴파일(크기 절약) |
| `GEMINI_TTS_ENABLED` | 1 | 0이면 스피커 음성 출력 없이 텍스트만 |
| `GEMINI_TTS_MODEL` | `gemini-2.5-flash-preview-tts` | 음성 합성 모델(AUDIO 출력 지원) |
| `GEMINI_TTS_VOICE` | `Kore` | 목소리 이름 |
| `SPEAKER_VOLUME` | 180 | 0~255 |
| `CHIME_ENABLED` | 1 | 녹음 시작·끝 알림음 |
| `SERVO_ENABLED` | 1 | 고개 끄덕임·좌우 둘러보기 (0 = 모터 안 움직임) |
| `SERVO_YAW_CENTER` | 460 | 좌우 서보 0점(공식 기본값) |
| `SERVO_PITCH_CENTER` | 620 | 위아래 서보 0점(공식 기본값) |
| `RGB_LED_ENABLED` | 1 | 몸통 아래 LED 12개 (0 = 끔) |

## 4. 빌드와 업로드

이 브랜치의 `platformio.ini` 는 **기본 빌드 대상이 StackChan** 입니다.

```bash
pio run                    # StackChan 빌드만
pio run -t upload          # 기기에 굽기
pio device monitor         # 시리얼 로그 (115200)
```

VS Code 에서는 하단 상태바의 **→(Upload)** 버튼을 누르면 됩니다.
StickS3 를 굽고 싶을 때는 `pio run -e m5stack-sticks3 -t upload` 처럼 env 를 지정합니다.

> 보드는 `m5stack-cores3` (PlatformIO espressif32 **6.12.0** 에 정식 포함) 입니다.
> 파티션은 보드 기본값 `default_16MB.csv`, PSRAM 은 `qio_qspi` 로 자동 설정됩니다.

**업로드가 안 될 때**: USB-C 데이터 케이블인지 확인하고, 그래도 안 되면 CoreS3 왼쪽 옆면의
**리셋 버튼을 누른 채로** 다시 `pio run -t upload` 를 실행하세요. 업로드가 끝나면 자동으로 재시작됩니다.

## 5. Wi-Fi 설정 (휴대폰에서)

기기에 Wi-Fi 를 넣지 않아도 됩니다. 켜면 설정 화면이 뜨고, 휴대폰으로 붙여서 고르면 끝입니다.

1. StackChan 전원을 켭니다. 저장된 Wi-Fi 가 없거나 연결에 실패하면(약 15초) 화면에 **`Wi-Fi 설정`** 안내가 뜨고
   AP **`StackChan-Setup`** 이 열립니다.
2. 휴대폰의 **Wi-Fi 설정**에서 **`StackChan-Setup`** 에 접속합니다(비밀번호 없음).
3. 설정 페이지가 자동으로 열립니다. 안 열리면 브라우저 주소창에 **`http://192.168.4.1`** 을 입력합니다.
4. 목록에서 집 Wi-Fi(**2.4GHz**)를 누르고 비밀번호를 넣은 뒤 **저장하고 연결**.
5. 스택찬이 재시작하며 그 Wi-Fi 에 붙습니다. 10~20초 뒤 얼굴 화면이 나옵니다.

- 비밀번호가 틀리면 다시 `StackChan-Setup` 이 뜹니다. 그때 다시 설정하면 됩니다.
- 한 번 저장하면 다음부터는 켜자마자 자동으로 붙습니다. 값은 기기 내부 플래시(NVS)에만 저장되고 GitHub 에 올라가지 않습니다.
- **다른 Wi-Fi 로 바꿀 때**: 아무 페이지에서나 **화면을 3초 이상 길게** 누릅니다(아래쪽에 진행 막대가 차오릅니다).
  다시 설정 화면이 뜹니다. 녹음·전송·재생 중에는 동작하지 않습니다.
- 저장된 값을 지우려면 설정 페이지 맨 아래 **저장된 설정 지우기**.
- 우선순위: **휴대폰에서 저장한 값 > `include/stackchan_config.h`** 의 예비 값.

## 6. 사용법 (버튼이 없습니다 — 전부 터치)

| 동작 | 얼굴 페이지 | 대시보드 페이지 | 답변 페이지 |
| --- | --- | --- | --- |
| **톡** | 말하기 시작 / 녹음 중이면 **그만하고 전송** / 말하는 중이면 **멈춤** | `status.json` 즉시 새로고침 | 답변을 **다시 읽어 주기** / 말하는 중이면 멈춤 |
| **좌우로 넘기기** | 다음·이전 페이지 | 다음·이전 페이지 | 다음·이전 페이지 |
| **3초 길게** | Wi-Fi 설정 모드(AP) | 같음 | 같음 |

- **얼굴 페이지**
  - 아이들: 가끔 깜빡이고, 12~18초마다 고개를 천천히 좌우로 둘러봅니다.
  - **듣는 중**: 눈이 커지고 머리 둘레에 파형 링이 퍼집니다. 아래 패널에 `듣는 중… 2.4 / 8초` 와
    녹음 진행 막대(시안), 소리 크기 막대(초록)가 나옵니다. 몸통 LED 는 시안색.
  - **생각 중**: 눈이 살짝 감기고 머리 위에 점 3개가 움직입니다. 고개를 갸웃합니다. LED 는 보라색.
  - **답 도착**: `^ ^` 눈에 웃는 입, 끄덕끄덕. 답변 페이지로 자동으로 넘어갑니다. LED 는 주황색.
  - **말하는 중**: 입 모양이 실제 음성 파형에 맞춰 벌어졌다 닫힙니다(합성음을 미리 분석해 둔 것).
  - **오류**: 눈이 처지고 입이 내려갑니다. 아래 패널에 이유가 나오고 `톡: 다시 시도`.
- 녹음은 **8초**(`GEMINI_RECORD_SEC`)에서 자동으로 끝나고 전송됩니다. 중간에 말을 마쳤으면 톡 한 번 더.
- 답이 **두 줄 이내면 얼굴 페이지 아래 패널에 그대로** 나와서 말하는 입 모양을 계속 볼 수 있고,
  두 줄을 넘으면 **답변 페이지로 자동으로 넘어갑니다**. 답변 페이지는 3초마다 자동으로 넘어가며 나머지를 보여 줍니다.
- 오른쪽 위에 페이지 점(1/2/3)과 배터리 잔량이 표시됩니다.
- 첫 부팅 때는 고개를 한 번 끄덕이며 인사합니다.

### 음성 질문은 어떻게 처리되나

1. `M5.Mic`(CoreS3 의 ES7210)으로 **16kHz / 16bit / 모노** 녹음 → PSRAM 버퍼
2. 표준 44바이트 WAV 헤더를 붙이고 base64 인코딩
3. `POST https://generativelanguage.googleapis.com/v1beta/models/{모델}:generateContent?key={키}` 한 번,
   본문에 `inline_data`(`mime_type: "audio/wav"`)와 "한국어로 2~3문장, 90자 이내" 지시문을 함께 전송
4. 응답 JSON 에서 `candidates[0].content.parts[].text` 만 골라(사고 과정 파트 제외) 화면에 표시
5. 같은 텍스트를 TTS 모델에 한 번 더 보내(`responseModalities: ["AUDIO"]`, `prebuiltVoiceConfig.voiceName`)
6. 응답 `inlineData.data`(base64)를 PSRAM 에 받아 디코딩 → 16bit 모노 24kHz PCM → `playRaw(...)` 로 재생

> CoreS3 은 마이크(ES7210)와 스피커(AW88298)가 같은 I2S 선을 공유합니다.
> 그래서 녹음 전에 `M5.Speaker.end()`, 재생 전에 `M5.Mic.end()` 를 호출하고,
> 마이크 예열(약 1.2초, 이 동안 샘플이 0으로 들어올 수 있음) 뒤에 녹음을 시작합니다.

## 7. 몸(서보·LED)에 대해

| 항목 | 값 | 출처 |
| --- | --- | --- |
| 서보 통신 | UART1 / **TX=GPIO6, RX=GPIO7 / 1 Mbps** | `m5stack/StackChan` `firmware/main/hal/hal_servo.cpp` |
| 서보 종류 | Feetech SCS 시리얼 (위치 0~1000, 1스텝 ≈ 0.3125°) | 같음 |
| 좌우(yaw) | ID **1**, 0점 **460**, 가동 범위 약 ±128° | 같음 |
| 위아래(pitch) | ID **2**, 0점 **620**, 가동 범위 3°~87° | 같음 |
| 서보 전원 | PY32 I/O 익스팬더(I2C **0x6F**) 핀 0 = HIGH | `hal_io_expander.cpp` |
| RGB LED | 같은 익스팬더 핀 13, **12개**, 2바이트 RGB565 × 개수 | 같음 |

- 이 펌웨어는 **쓰기 전용**으로 서보를 움직입니다(위치 지정 패킷만 전송). 각도는 공식 펌웨어의
  가동 범위 안에서만, 그것도 ±10~20° 수준으로 조금씩만 움직이므로 부딪히지 않습니다.
- 움직임이 싫거나 모터 소리가 신경 쓰이면 `stackchan_config.h` 에서 `#define SERVO_ENABLED 0`.
- 정면이 살짝 틀어져 보이면 `SERVO_YAW_CENTER`(좌우) / `SERVO_PITCH_CENTER`(위아래)를 ±20 정도씩 조정하세요.
  (공식 펌웨어에서 0점을 다시 잡은 적이 있다면 그 값과 다를 수 있습니다)
- 몸통 LED 를 끄려면 `#define RGB_LED_ENABLED 0`.
- I/O 익스팬더가 없는 **맨 CoreS3** 에서도 펌웨어는 정상 동작합니다(서보·LED 만 조용히 꺼짐).

## 8. Gemini 무료 API 키 받기

1. <https://aistudio.google.com> 접속 → 구글 계정으로 로그인
2. **Get API key** (또는 API Keys) → **Create API key** → 프로젝트 선택 후 생성
3. `AIza...` 로 시작하는 키를 복사해 `include/stackchan_config.h` 의 `GEMINI_API_KEY` 에 넣고 다시 업로드

**무료 등급 요약(2026-12 기준)**

- 신용카드 등록이 필요 없고, 입력·출력 토큰이 무료입니다. 대신 **분당/일일 요청 한도**가 있습니다.
  한도는 프로젝트마다 다르며 AI Studio 의 Rate limits 화면에서 확인할 수 있습니다.
- 무료 등급으로 보낸 내용은 **구글 제품 개선에 사용될 수 있습니다**(EEA/영국/스위스 제외).
  회사 기밀·개인정보를 넣어 묻지 마세요.
- 모델 기본값은 `gemini-3.5-flash-lite`(오디오 입력 지원). `gemini-2.5-flash` 는 deprecated 라
  2026-12-01부터 3.5 Flash-Lite 로 자동 라우팅됩니다.
- **TTS(음성 합성)는 무료 미리보기 모델**이라 하루 한도가 매우 작습니다(대략 10회 수준).
  한도를 넘기면 소리 없이 **텍스트만** 나옵니다. 시리얼 로그의 `[tts]` 줄에서 이유를 볼 수 있습니다.
- 한도를 넘기면 화면에 `HTTP 429 (무료 한도)` 가 뜹니다. 잠시 뒤 다시 시도하세요.

## 9. 문제 해결

| 증상 | 확인할 것 |
| --- | --- |
| 화면에 `Wi-Fi 설정` / AP `StackChan-Setup` 이 뜬다 | 저장된 Wi-Fi 가 없거나 연결 실패. 폰으로 5장 설정 |
| 휴대폰에서 설정 페이지가 안 열린다 | 주소창에 `http://192.168.4.1` 직접 입력. 셀룰러 데이터를 잠시 끄면 확실 |
| 목록에 우리 집 Wi-Fi 가 없다 | 2.4GHz 인지 확인(5GHz 는 ESP32-S3 이 못 잡음) |
| 저장했는데 또 `StackChan-Setup` 이 뜬다 | 비밀번호 오타, 공유기 MAC 필터, SSID 숨김. 다시 설정 |
| 화면이 거꾸로 | `DISPLAY_ROTATION` 을 `3` 으로 |
| 화면이 240x320 으로 세로로 나온다 | 회전값이 안 맞은 것. 펌웨어가 자동으로 320x240 을 찾지만, 그래도 이상하면 `DISPLAY_ROTATION` 을 0/2/3 으로 시험 |
| 화면이 하얗거나 깜빡인다 | USB 전원으로 시험. 배터리 전압이 낮으면 LCD 백라이트가 흔들립니다 |
| 터치가 안 먹는다 | 화면 가장자리 대신 가운데를 또박또박. 부팅 직후 3초간은 터치를 읽지 않습니다 |
| 1페이지에 `status.json HTTP 404` | 저장소 이름·브랜치가 `main`, 파일 이름이 `status.json` 인지 |
| 값이 안 바뀜 | 커밋 후 최대 5분, 또는 대시보드에서 톡 |
| `GEMINI_API_KEY 없음` | `include/stackchan_config.h` 에 키를 넣고 다시 업로드 |
| `HTTP 403 (키/권한)` | 키 오타, 또는 해당 모델이 무료 등급에서 제공되지 않음 |
| `HTTP 429 (무료 한도)` | 무료 등급 요청 한도 초과. 잠시 대기 |
| 마이크가 무음 / `녹음이 너무 짧습니다` | 마이크 구멍을 가리지 않았는지, 조금 더 크게·길게 말하기, `GEMINI_RECORD_SEC` 늘리기 |
| 답은 나오는데 소리가 없다 | `SPEAKER_VOLUME`, `GEMINI_TTS_ENABLED 1`, TTS 무료 한도(시리얼 `[tts]` 로그) |
| 고개가 안 움직인다 | `SERVO_ENABLED 1` 인지, 시리얼 로그의 `[body] IO 확장 버전` 값이 `0xFF` 가 아닌지(익스팬더 미검출), 서보 케이블 |
| 고개가 한쪽으로 치우쳐 있다 | `SERVO_YAW_CENTER` / `SERVO_PITCH_CENTER` 미세 조정 |
| 업로드 실패 | 데이터 케이블인지 확인, 리셋 버튼을 누른 채 재시도 |

시리얼 로그(`pio device monitor`)에서 확인할 수 있는 줄:

```
[body] IO 확장 버전 0x12 OK     ← 서보 전원·LED 익스팬더 인식
[wifi] iptime 연결됨, IP 192.168.0.23
[tts] 재생 48000 samples @ 24000Hz
[tts] HTTP 429 — 텍스트만 표시
```

## 10. 파일 구조

```
platformio.ini                        # 기본 env = m5stack-stackchan, StickS3 env 도 유지
include/stackchan_config.example.h    # StackChan 설정 템플릿 → stackchan_config.h 로 복사
include/config.example.h              # (StickS3 용, 그대로)
src/stackchan/main.cpp                # StackChan 한글 펌웨어 전체 (얼굴·대시보드·Gemini·Wi-Fi 포털·서보/LED)
src/main.cpp                          # (StickS3 용, 그대로)
status.json                           # 두 펌웨어가 함께 읽는 데이터 (공개 정보만)
README_STACKCHAN.md                   # 이 문서
README.md                             # StickS3 미니 모니터 문서 (그대로)
```

## 11. 참고

- M5Stack StackChan 공식 문서(핀맵): <https://docs.m5stack.com/en/StackChan>
- StackChan 공식 펌웨어(서보·I/O 익스팬더 값의 출처): <https://github.com/m5stack/StackChan>
- M5Unified / M5GFX: <https://github.com/m5stack/M5Unified> · <https://github.com/m5stack/M5GFX>
- Gemini API 문서: <https://ai.google.dev/gemini-api/docs>
