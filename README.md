# Room Air Server

ESP32와 MQTT로 방의 조명, 에어컨, 선풍기를 제어하고 온·습도 상태를 확인하는 웹 기반 리모컨 서버입니다. Express API, 내장 MQTT 브로커, 설치 가능한 PWA 웹 화면을 하나의 Node.js 프로세스로 제공합니다.

## 주요 기능

- 관리자 비밀번호 기반 로그인 및 JWT 인증
- 조명 켜기, 끄기, 토글
- 에어컨 전원, 냉방, 제습 제어
- 선풍기 전원, 회전, 풍속, 모드 제어
- ESP32 온라인 상태와 장치 상태 확인
- 온도 및 습도 표시
- MQTT로 명령 발행 및 상태 수신
- 마지막 장치 상태를 `state.json`에 저장
- 모바일 홈 화면에 설치할 수 있는 PWA 지원

## 구성

```text
웹 브라우저(PWA)
    │ HTTP / REST API
    ▼
Express 서버 ─── state.json
    │
    │ MQTT (내장 Aedes 브로커)
    ▼
ESP32 방 제어기 ─── 조명 / 에어컨 / 선풍기 / 센서
```

Express 서버의 기본 포트는 `3000`, MQTT 브로커의 기본 포트는 `1883`입니다.

## 요구 사항

- Node.js 18 이상 권장
- npm
- 서버의 MQTT 포트에 연결할 수 있는 ESP32 또는 MQTT 클라이언트

## 설치 및 실행

1. 저장소를 내려받고 프로젝트 디렉터리로 이동합니다.
2. 의존성을 설치합니다.

   ```bash
   npm install
   ```

3. 프로젝트 루트에 `.env` 파일을 작성합니다.

   ```dotenv
   PORT=3000
   MQTT_PORT=1883
   ADMIN_PASSWORD=안전한_관리자_비밀번호
   JWT_SECRET=충분히_길고_무작위인_문자열
   ```

4. 서버를 실행합니다.

   ```bash
   npm start
   ```

5. 브라우저에서 `http://localhost:3000`을 엽니다.

개발용 실행 명령도 현재는 같은 방식으로 동작합니다.

```bash
npm run dev
```

> `.env`를 생략하면 서버는 기본 관리자 비밀번호 `1234`와 기본 JWT 시크릿을 사용합니다. 외부에서 접근 가능한 환경에서는 반드시 두 값을 변경하세요.

## 환경 변수

| 변수 | 기본값 | 설명 |
| --- | --- | --- |
| `PORT` | `3000` | HTTP 서버 포트 |
| `MQTT_PORT` | `1883` | 내장 MQTT 브로커의 TCP 포트 |
| `ADMIN_PASSWORD` | `1234` | 웹 화면 로그인 비밀번호 |
| `JWT_SECRET` | `change_this_secret` | JWT 서명에 사용하는 비밀 키 |

## MQTT 연동

ESP32의 MQTT 클라이언트 ID는 `esp32-room-controller`여야 합니다. 서버는 이 클라이언트의 연결 및 연결 해제를 감지해 온라인 상태를 갱신합니다.

| 토픽 | 방향 | 내용 |
| --- | --- | --- |
| `room/cmd` | 서버 → ESP32 | 문자열 형식의 제어 명령 |
| `room/state` | ESP32 → 서버 | JSON 형식의 장치 및 센서 상태 |
| `room/availability` | ESP32 → 서버 | `online` 또는 `offline` |

### 지원 명령

```text
light_on
light_off
light_toggle
aircon_power_on
aircon_power_off
aircon_power_cool
aircon_dry
fan_power_toggle
fan_vertical
fan_horizontal
fan_speed_down
fan_speed_up
fan_mode
state_request
```

### 상태 메시지 예시

ESP32는 `room/state` 토픽으로 다음과 같은 JSON을 발행할 수 있습니다. 전달된 필드만 기존 상태에 병합됩니다.

```json
{
  "light": {
    "power": "off"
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
    "humidity": 58
  }
}
```

## REST API

로그인을 제외한 API에는 다음 헤더가 필요합니다.

```http
Authorization: Bearer <JWT_TOKEN>
```

| 메서드 | 경로 | 인증 | 설명 |
| --- | --- | --- | --- |
| `POST` | `/api/login` | 불필요 | 비밀번호로 로그인하고 JWT 발급 |
| `GET` | `/api/state` | 필요 | 현재 저장된 방 상태 조회 |
| `POST` | `/api/command` | 필요 | MQTT 제어 명령 발행 |
| `POST` | `/api/logout` | 필요 | 로그아웃 응답 반환 |

로그인 요청 예시:

```json
{
  "password": "관리자_비밀번호"
}
```

명령 요청 예시:

```json
{
  "command": "aircon_power_cool"
}
```

ESP32가 오프라인이면 `state_request`를 제외한 명령 요청은 HTTP `409`로 거절됩니다. 발급된 JWT의 유효 기간은 365일입니다.

## 프로젝트 구조

```text
.
├── server.js          # Express API, MQTT 브로커 및 상태 관리
├── state.json         # 마지막으로 수신한 방 상태
├── public/            # 현재 서비스되는 PWA 정적 파일
├── public1/           # 이전 또는 대체 UI 리소스
├── public2/           # 이전 또는 대체 UI 리소스
├── package.json       # npm 스크립트와 의존성
└── .env               # 로컬 환경 변수(커밋하지 않음)
```

현재 Express 정적 경로는 `public/`입니다. `public1/`과 `public2/`는 서버에서 직접 제공하지 않습니다.

## 운영 시 참고 사항

- MQTT 브로커에는 현재 별도의 사용자 인증이나 TLS가 없습니다. 신뢰할 수 있는 내부 네트워크에서 사용하거나 방화벽·VPN·리버스 프록시 등으로 접근을 제한하세요.
- HTTPS 배포 시 Express 앞에 Nginx, Caddy 같은 리버스 프록시를 두는 방식을 권장합니다.
- `state.json`은 서버 실행 중 자동으로 갱신되므로 운영 데이터로 취급해야 합니다.
- 로그아웃 API는 서버에서 토큰을 폐기하지 않습니다. 웹 클라이언트가 로컬에 저장한 토큰을 제거하는 방식입니다.

## 라이선스

ISC
