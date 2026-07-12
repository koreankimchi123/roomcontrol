# Room Air Server

ESP32로 니방을 스마트하게 바꿔보세요.    
방의 조명, 에어컨, 선풍기와 온·습도 센서를 제어하는 스마트 홈 프로젝트입니다.Node.js 서버가 웹 리모컨과 MQTT 브로커를 제공하고, ESP32 펌웨어가 실제 장치를 제어하면서 Apple HomeKit과도 연동됩니다.

## 주요 기능

- 모바일 웹/PWA에서 방 상태 조회 및 장치 제어
- ESP32와 서버 간 MQTT 통신
- 서보 모터와 로컬 버튼을 이용한 조명 제어
- IR RAW 신호를 이용한 에어컨 및 선풍기 제어
- AHT10/AHT20 계열 센서의 온도·습도 측정
- Apple HomeKit에서 조명, 에어컨, 선풍기, 센서 사용
- 관리자 비밀번호 로그인 및 JWT 인증
- 마지막 상태를 `state.json`에 저장

## 시스템 구성

```text
웹 브라우저 / PWA ── HTTP API ── Node.js 서버
                                      │
Apple Home 앱 ──────────────── ESP32  │ MQTT
                                  │   │
                                  ├── 조명 서보/출력/버튼
                                  ├── IR 송신기 → 에어컨/선풍기
                                  └── AHT 온·습도 센서
```

Node.js 프로세스 안에서 Express HTTP 서버와 Aedes MQTT 브로커가 함께 실행됩니다.

## 프로젝트 구조

```text
.
├── server.js
├── package.json
├── state.json
├── public/
│   ├── index.html
│   ├── app.js
│   ├── style.css
│   ├── manifest.json
│   └── sw.js
└── sketch_jul10a/
    └── sketch_jul10a.ino
```

- `server.js`: Express API, MQTT 브로커, 인증 및 상태 저장
- `public/`: 현재 서비스되는 PWA 정적 파일
- `sketch_jul10a/sketch_jul10a.ino`: ESP32용 Arduino 펌웨어
- `state.json`: 서버가 마지막으로 수신한 상태

## 준비물

### 서버

- Node.js 18 이상 권장
- npm
- ESP32와 같은 네트워크에 연결된 PC 또는 서버

### 하드웨어

- ESP32 개발 보드
- 서보 모터
- IR 송신 LED 또는 IR 송신 모듈
- AHT10 또는 AHT20 계열 I2C 온·습도 센서
- 조명 제어용 버튼 및 필요한 구동 회로
- 각 부품에 맞는 안정적인 전원 공급 장치

서보와 IR LED를 ESP32 핀에서 직접 구동하지 말고, 소비 전류에 맞는 외부 전원과 트랜지스터 등의 구동 회로를 사용하세요. 외부 전원과 ESP32의 GND는 공통으로 연결해야 합니다.

## 핀 배치

현재 아두이노 스케치의 기본 핀은 다음과 같습니다.

| GPIO | 용도 | 설정 |
| --- | --- | --- |
| `13` | 조명 스위치를 움직이는 서보 | PWM, 50 Hz |
| `2` | ESP32 내장 LED | 출력 |
| `15` | 조명 상태/제어 출력 | 출력 |
| `4` | 조명 로컬 버튼 | `INPUT_PULLUP`, 눌렀을 때 GND |
| `27` | IR 송신 | 출력, HIGH 활성 |
| `21` | AHT 센서 SDA | I2C |
| `22` | AHT 센서 SCL | I2C |

GPIO 4는 버튼에 사용되므로 IR 송신은 GPIO 27로 구성되어 있습니다. 보드에 따라 부팅 스트랩 핀의 동작이 다를 수 있으므로 GPIO 2와 15에 연결한 회로가 부팅을 방해하지 않는지 확인하세요.

## 1. Node.js 서버 설정

의존성을 설치합니다.

```bash
npm install
```

프로젝트 루트에 `.env` 파일을 만듭니다.

```dotenv
PORT=3000
MQTT_PORT=1883
ADMIN_PASSWORD=안전한_관리자_비밀번호
JWT_SECRET=충분히_길고_무작위인_문자열
```

| 변수 | 기본값 | 설명 |
| --- | --- | --- |
| `PORT` | `3000` | 웹 및 REST API 포트 |
| `MQTT_PORT` | `1883` | ESP32가 접속할 MQTT TCP 포트 |
| `ADMIN_PASSWORD` | `1234` | 웹 로그인 비밀번호 |
| `JWT_SECRET` | `change_this_secret` | JWT 서명 키 |

서버를 실행합니다.

```bash
npm start
```

브라우저에서 `http://<서버-IP>:<PORT>`에 접속합니다. `npm run dev`도 현재 `npm start`와 동일하게 서버를 실행합니다.

> 운영 환경에서는 기본 비밀번호와 JWT 키를 절대 사용하지 마세요. `.env`에는 민감한 값이 있으므로 저장소에 커밋하지 마세요.

## 2. ESP32 펌웨어 설정

### Arduino 라이브러리

Arduino IDE의 라이브러리 매니저에서 다음 라이브러리를 설치합니다.

- HomeSpan
- ESP32Servo
- PubSubClient
- Adafruit AHTX0
- Adafruit Unified Sensor 및 위 라이브러리가 요구하는 의존성

`WiFi`와 `Wire`는 ESP32 Arduino 코어에 포함됩니다. Arduino IDE의 보드 매니저에서 Espressif의 ESP32 보드 패키지도 설치하고 사용하는 ESP32 보드를 선택하세요.

### 네트워크 설정

`sketch_jul10a/sketch_jul10a.ino` 상단에서 다음 값을 수정합니다.

```cpp
const char* WIFI_SSID = "내_WiFi_이름";
const char* WIFI_PASSWORD = "내_WiFi_비밀번호";

const char* MQTT_SERVER = "192.168.0.10"; // Node.js 서버의 LAN IP
const int MQTT_PORT = 1883;               // 서버의 MQTT_PORT와 동일
```

중요한 점은 다음과 같습니다.

- `MQTT_SERVER`에는 `localhost`가 아닌 Node.js 서버 PC의 실제 LAN IP를 입력합니다.
- 아두이노의 `MQTT_PORT`와 서버 `.env`의 `MQTT_PORT`는 반드시 같아야 합니다.
- HTTP `PORT`와 MQTT `MQTT_PORT`는 서로 다른 포트입니다.
- 현재 저장소의 스케치에 적힌 MQTT 포트는 서버 기본값과 일치하지 않으므로 업로드 전에 수정해야 합니다.
- Wi-Fi 정보를 코드에 저장하지 않으려면 `homeSpan.setWifiCredentials(...)` 호출을 제거하고 HomeSpan 시리얼 CLI의 `W` 명령으로 설정할 수 있습니다.

설정을 마친 뒤 `sketch_jul10a.ino`를 ESP32에 업로드합니다. 시리얼 모니터의 전송 속도는 `115200` baud입니다.

## 3. HomeKit 연결

펌웨어는 ESP32를 `방 제어기`라는 HomeKit 브리지로 등록하고 다음 액세서리를 제공합니다.

- 불스위치
- 에어컨 전원, 파워냉방, 제습
- 선풍기 전원, 상하바람, 좌우바람, 풍량 조절, 모드 변경
- 방 온도 및 습도

Home 앱에서 액세서리를 추가하고 스케치의 `homeSpan.setPairingCode(...)`에 설정된 코드를 사용합니다. 저장소에 포함된 기본 페어링 코드는 공개된 값이므로 실제 설치 전 반드시 새로운 8자리 코드로 변경하세요.

HomeKit 연결이 필요하지 않더라도 현재 펌웨어의 Wi-Fi 처리와 메인 루프는 HomeSpan을 사용하므로 HomeSpan 라이브러리가 필요합니다.

## MQTT 통신 규약

ESP32의 MQTT 클라이언트 ID는 `esp32-room-controller`입니다. 서버는 이 ID의 연결과 연결 해제를 감지하여 `online` 상태를 갱신합니다.

| 토픽 | 방향 | 형식 | 설명 |
| --- | --- | --- | --- |
| `room/cmd` | 서버 → ESP32 | 문자열 | 장치 제어 명령 |
| `room/state` | ESP32 → 서버 | JSON, retained | 전체 장치 및 센서 상태 |
| `room/availability` | ESP32 → 서버 | 문자열, retained | `online` 상태 알림 |

ESP32는 연결 직후와 상태 변경 시 전체 상태를 발행하며, 센서 상태는 10초마다 갱신합니다. 서버는 수신한 상태를 `state.json`에 병합해 저장합니다.

### 지원 명령

| 장치 | 명령 | 동작 |
| --- | --- | --- |
| 조명 | `light_on` | 켜기 |
| 조명 | `light_off` | 끄기 |
| 조명 | `light_toggle` | 현재 상태 반전 |
| 에어컨 | `aircon_power_on` | 일반 냉방 켜기 |
| 에어컨 | `aircon_power_off` | 끄기 |
| 에어컨 | `aircon_power_cool` | 파워냉방 |
| 에어컨 | `aircon_dry` | 제습 |
| 선풍기 | `fan_power_toggle` | 전원 토글 |
| 선풍기 | `fan_vertical` | 상하바람 |
| 선풍기 | `fan_horizontal` | 좌우바람 |
| 선풍기 | `fan_speed_down` | 풍량 낮추기 |
| 선풍기 | `fan_speed_up` | 풍량 높이기 |
| 선풍기 | `fan_mode` | 모드 변경 |
| 상태 | `state_request` | 전체 상태 즉시 발행 |

### 상태 메시지 예시

```json
{
  "online": true,
  "light": {
    "power": "on"
  },
  "aircon": {
    "power": "on",
    "mode": "cool"
  },
  "fan": {
    "power": "on",
    "lastAction": "speed_up"
  },
  "sensor": {
    "temperature": 24.2,
    "humidity": 58.0
  }
}
```

에어컨과 선풍기 상태는 IR 송신 결과를 ESP32가 추정한 값입니다. 기존 리모컨이나 제품 본체에서 직접 조작하면 실제 상태와 표시 상태가 달라질 수 있습니다. 특히 선풍기 전원은 토글 신호만 사용하므로 이 제한이 있습니다.

## REST API

`/api/login`을 제외한 요청에는 JWT가 필요합니다.

```http
Authorization: Bearer <JWT_TOKEN>
```

| 메서드 | 경로 | 인증 | 설명 |
| --- | --- | --- | --- |
| `POST` | `/api/login` | 불필요 | 비밀번호 확인 및 365일 유효 JWT 발급 |
| `GET` | `/api/state` | 필요 | 현재 상태 조회 |
| `POST` | `/api/command` | 필요 | MQTT 명령 발행 |
| `POST` | `/api/logout` | 필요 | 로그아웃 성공 응답 |

로그인 요청:

```json
{
  "password": "관리자_비밀번호"
}
```

명령 요청:

```json
{
  "command": "aircon_power_cool"
}
```

ESP32가 오프라인이면 `state_request` 이외의 명령은 HTTP `409`로 거절됩니다. 웹 UI는 에어컨 IR 신호의 안정성을 위해 에어컨 명령을 짧은 간격으로 두 번 요청합니다.

## 시작 순서

1. Node.js 서버의 `.env`를 설정합니다.
2. 서버를 실행하고 HTTP 및 MQTT 포트가 열렸는지 확인합니다.
3. 스케치의 Wi-Fi, 서버 IP, MQTT 포트를 설정합니다.
4. ESP32에 스케치를 업로드합니다.
5. 시리얼 모니터에서 Wi-Fi와 MQTT 연결 메시지를 확인합니다.
6. 웹 페이지에 로그인하여 온라인 상태와 센서 값을 확인합니다.
7. 필요하면 Apple Home 앱에 HomeKit 브리지를 추가합니다.

## 문제 해결

### 웹에서 ESP32가 오프라인으로 표시됨

- ESP32와 서버가 같은 네트워크에 있는지 확인합니다.
- `MQTT_SERVER`가 서버의 실제 LAN IP인지 확인합니다.
- 스케치와 `.env`의 MQTT 포트가 같은지 확인합니다.
- 운영체제 방화벽에서 MQTT 포트의 인바운드 TCP 연결을 허용합니다.
- 시리얼 모니터에서 `MQTT connecting` 메시지와 오류 코드를 확인합니다.

### 웹은 열리지만 MQTT가 연결되지 않음

웹 포트와 MQTT 포트를 혼동하지 않았는지 확인하세요. 예를 들어 웹 서버가 `3000`, MQTT가 `1883`이라면 스케치에는 `1883`을 입력해야 합니다.

### 온·습도가 표시되지 않음

- 센서가 AHT10/AHT20 계열인지 확인합니다.
- SDA GPIO 21, SCL GPIO 22 및 전원 배선을 확인합니다.
- 시리얼 모니터에서 `AHT 온습도 센서 연결 성공` 메시지를 확인합니다.

### IR 제어가 동작하지 않음

- IR 송신 핀이 GPIO 27인지 확인합니다.
- IR LED의 극성, 구동 회로와 전원 상태를 확인합니다.
- 현재 RAW 데이터가 실제 사용하는 에어컨과 선풍기 리모컨에서 캡처한 신호인지 확인합니다.
- 송신 모듈이 LOW 활성이라면 스케치의 `IR_ON`과 `IR_OFF` 정의를 반대로 설정해야 합니다.

### 조명 서보 방향이 반대이거나 이동량이 맞지 않음

`driveLightServo()`의 `myservo.write(0)`과 `myservo.write(70)` 각도를 실제 스위치 구조에 맞게 조정합니다.

## 보안 및 운영 참고

- 내장 MQTT 브로커에는 사용자 인증과 TLS가 없습니다. 신뢰할 수 있는 내부망에서 사용하고 방화벽 또는 VPN으로 접근을 제한하세요.
- 외부 공개가 필요하면 HTTPS 리버스 프록시와 추가 접근 제어를 구성하세요.
- HomeKit 페어링 코드, Wi-Fi 비밀번호, 관리자 비밀번호와 JWT 키를 공개 저장소에 올리지 마세요.
- `/api/logout`은 서버에서 JWT를 폐기하지 않으며, 웹 클라이언트가 저장한 토큰을 제거하는 방식입니다.

## 라이선스

ISC
