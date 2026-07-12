#include "HomeSpan.h"
#include <ESP32Servo.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_AHTX0.h>

// ======================================================
// WiFi / MQTT 설정
// ======================================================

// HomeSpan에서 WiFi 정보를 직접 넣는 방식.
// 보안상 코드에 비밀번호를 넣는 게 싫으면 이 두 줄은 비워두고,
// HomeSpan Serial Monitor에서 W 명령으로 WiFi를 설정해도 됨.
const char* WIFI_SSID = "";
const char* WIFI_PASSWORD = "";

// Node.js 서버 IP
const char* MQTT_SERVER = "";
const int MQTT_PORT = 3000;

const char* MQTT_CLIENT_ID = "esp32-room-controller";

const char* TOPIC_CMD = "room/cmd";
const char* TOPIC_STATE = "room/state";
const char* TOPIC_AVAILABILITY = "room/availability";

WiFiClient espClient;
PubSubClient mqtt(espClient);

unsigned long lastMqttConnectAttempt = 0;
const unsigned long MQTT_RETRY_INTERVAL = 3000;

// ======================================================
// 핀 설정
// ======================================================

// 전등 / 서보
static const int SERVO_PIN = 13;
static const int INNER_LED_PIN = 2;
static const int LIGHT_OUT_PIN = 15;

// 기존 코드의 버튼 핀
static const int BTN_PIN = 4;

// IR 송신 핀
// GPIO4는 버튼과 충돌하므로 IR은 GPIO27로 변경
static const int IR_SEND_PIN = 27;

// I2C 온습도 센서
static const int I2C_SDA = 21;
static const int I2C_SCL = 22;

// 대부분 IR 송신 모듈은 HIGH일 때 송신
#define IR_ON HIGH
#define IR_OFF LOW

// ======================================================
// 전역 상태
// ======================================================

bool lightOn = false;

String airconPower = "unknown";   // on / off / unknown
String airconMode = "unknown";    // cool / power_cool / dry / off / unknown

// 선풍기 전원은 리모컨 신호가 토글 방식이므로 ESP32가 추정 상태를 기억합니다.
// 실제 리모컨이나 본체 버튼으로 조작하면 상태가 달라질 수 있습니다.
String fanPower = "unknown";      // on / off / unknown
String fanLastAction = "none";    // power / vertical / horizontal / speed_down / speed_up / mode

float currentTemperature = NAN;
float currentHumidity = NAN;

unsigned long lastSensorPublish = 0;
const unsigned long SENSOR_PUBLISH_INTERVAL = 10000;

// 버튼 디바운스
unsigned long lastDebounceTime = 0;
const unsigned long debounceMs = 25;
int lastBtnRead = HIGH;
int stableBtnState = HIGH;

Servo myservo;
Adafruit_AHTX0 aht;
bool sensorReady = false;

// ======================================================
// 함수 사전 선언
// ======================================================

enum ChangeSource {
  SRC_HOMEKIT,
  SRC_MQTT,
  SRC_BUTTON,
  SRC_SYSTEM
};

void publishFullState();
void applyLightState(bool newState, ChangeSource source);
void applyAirconCommand(String cmd, ChangeSource source);
void applyFanCommand(String cmd, ChangeSource source);
void updateHomeKitLight();
void updateHomeKitAircon();
void updateHomeKitFan();
void updateHomeKitSensor();

// ======================================================
// HomeKit 서비스 포인터
// ======================================================

struct HomeLightService;
struct AirconPowerService;
struct AirconPowerCoolService;
struct AirconDryService;
struct HomeTempSensorService;
struct HomeHumiditySensorService;
struct FanPowerService;
struct FanMomentaryService;

HomeLightService *homeLight = nullptr;
AirconPowerService *homeAirconPower = nullptr;
AirconPowerCoolService *homeAirconPowerCool = nullptr;
AirconDryService *homeAirconDry = nullptr;
HomeTempSensorService *homeTempSensor = nullptr;
HomeHumiditySensorService *homeHumiditySensor = nullptr;

FanPowerService *homeFanPower = nullptr;
FanMomentaryService *homeFanVertical = nullptr;
FanMomentaryService *homeFanHorizontal = nullptr;
FanMomentaryService *homeFanSpeedDown = nullptr;
FanMomentaryService *homeFanSpeedUp = nullptr;
FanMomentaryService *homeFanMode = nullptr;

// ======================================================
// HomeKit - 전등 서비스
// ======================================================

struct HomeLightService : Service::LightBulb {
  SpanCharacteristic *power;
  int ledPin;

  HomeLightService(int ledPin) : Service::LightBulb() {
    new Characteristic::Name("불스위치");
    power = new Characteristic::On();

    this->ledPin = ledPin;
    pinMode(ledPin, OUTPUT);
    digitalWrite(ledPin, LOW);
  }

  boolean update() {
    bool newState = power->getNewVal();
    applyLightState(newState, SRC_HOMEKIT);
    return true;
  }

  void setFromSystem(bool state) {
    power->setVal(state);
  }
};

// ======================================================
// HomeKit - 에어컨 전원 서비스
// ======================================================

struct AirconPowerService : Service::Switch {
  SpanCharacteristic *power;

  AirconPowerService() : Service::Switch() {
    new Characteristic::Name("에어컨 전원");
    power = new Characteristic::On();
  }

  boolean update() {
    bool newState = power->getNewVal();

    if (newState) {
      applyAirconCommand("aircon_power_on", SRC_HOMEKIT);
    } else {
      applyAirconCommand("aircon_power_off", SRC_HOMEKIT);
    }

    return true;
  }

  void setFromSystem(bool state) {
    power->setVal(state);
  }
};

// ======================================================
// HomeKit - 에어컨 파워냉방 서비스
// ======================================================

struct AirconPowerCoolService : Service::Switch {
  SpanCharacteristic *power;

  AirconPowerCoolService() : Service::Switch() {
    new Characteristic::Name("에어컨 파워냉방");
    power = new Characteristic::On();
  }

  boolean update() {
    bool newState = power->getNewVal();

    if (newState) {
      applyAirconCommand("aircon_power_cool", SRC_HOMEKIT);
    } else {
      // 파워냉방 스위치를 끄면 에어컨 OFF로 처리
      if (airconMode == "power_cool") {
        applyAirconCommand("aircon_power_off", SRC_HOMEKIT);
      }
    }

    return true;
  }

  void setFromSystem(bool state) {
    power->setVal(state);
  }
};

// ======================================================
// HomeKit - 에어컨 제습 서비스
// ======================================================

struct AirconDryService : Service::Switch {
  SpanCharacteristic *power;

  AirconDryService() : Service::Switch() {
    new Characteristic::Name("에어컨 제습");
    power = new Characteristic::On();
  }

  boolean update() {
    bool newState = power->getNewVal();

    if (newState) {
      applyAirconCommand("aircon_dry", SRC_HOMEKIT);
    } else {
      // 제습 스위치를 끄면 에어컨 OFF로 처리
      if (airconMode == "dry") {
        applyAirconCommand("aircon_power_off", SRC_HOMEKIT);
      }
    }

    return true;
  }

  void setFromSystem(bool state) {
    power->setVal(state);
  }
};


// ======================================================
// HomeKit - 선풍기 서비스
// ======================================================

// 선풍기 전원은 하나의 토글 IR 코드만 있으므로,
// HomeKit 스위치의 ON/OFF 변화마다 같은 IR 코드를 송신합니다.
struct FanPowerService : Service::Switch {
  SpanCharacteristic *power;

  FanPowerService() : Service::Switch() {
    new Characteristic::Name("선풍기 전원");
    power = new Characteristic::On();
  }

  boolean update() {
    applyFanCommand("fan_power_toggle", SRC_HOMEKIT);
    return true;
  }

  void setFromSystem(bool state) {
    power->setVal(state);
  }
};

// 상하/좌우/풍량/모드는 순간 동작 버튼입니다.
// Home 앱에서 켜면 명령을 한 번 전송한 뒤 자동으로 OFF로 돌아갑니다.
struct FanMomentaryService : Service::Switch {
  SpanCharacteristic *power;
  String command;

  FanMomentaryService(const char *name, const char *command)
      : Service::Switch(), command(command) {
    new Characteristic::Name(name);
    power = new Characteristic::On(false);
  }

  boolean update() {
    bool pressed = power->getNewVal();

    if (pressed) {
      applyFanCommand(command, SRC_HOMEKIT);
      power->setVal(false);
    }

    return true;
  }

  void reset() {
    power->setVal(false);
  }
};

// ======================================================
// HomeKit - 온도 센서
// ======================================================

struct HomeTempSensorService : Service::TemperatureSensor {
  SpanCharacteristic *temp;

  HomeTempSensorService() : Service::TemperatureSensor() {
    new Characteristic::Name("방 온도");
    temp = new Characteristic::CurrentTemperature(0);
  }

  void setFromSystem(float value) {
    if (!isnan(value)) {
      temp->setVal(value);
    }
  }
};

// ======================================================
// HomeKit - 습도 센서
// ======================================================

struct HomeHumiditySensorService : Service::HumiditySensor {
  SpanCharacteristic *humidity;

  HomeHumiditySensorService() : Service::HumiditySensor() {
    new Characteristic::Name("방 습도");
    humidity = new Characteristic::CurrentRelativeHumidity(0);
  }

  void setFromSystem(float value) {
    if (!isnan(value)) {
      humidity->setVal(value);
    }
  }
};

// ======================================================
// IR RAW DATA
// ======================================================

// 에어컨 켜기
uint16_t rawPowerOn[59] = {
  3110, 9800,
  462, 1606, 466, 554, 468, 554, 466, 552,
  468, 1578, 458, 562, 462, 558, 460, 562,
  488, 554, 466, 554, 468, 554, 464, 556,
  464, 556, 466, 554, 466, 554, 466, 554,
  464, 558, 466, 558, 460, 1602, 470, 1576,
  464, 558, 458, 1586, 458, 582, 466, 554,
  466, 554, 466, 1578, 492, 1576, 464, 1576,
  438
};

// 에어컨 끄기
uint16_t rawPowerOff[59] = {
  3078, 9852,
  442, 1604, 492, 552, 468, 554, 468, 552,
  470, 1574, 438, 580, 440, 580, 438, 582,
  462, 1608, 438, 1600, 494, 550, 470, 550,
  470, 550, 468, 554, 468, 552, 468, 554,
  468, 552, 444, 576, 440, 582, 440, 580,
  440, 580, 442, 1602, 438, 608, 468, 1574,
  468, 552, 470, 550, 470, 552, 468, 1572,
  468
};

// 파워냉방
uint16_t rawPowerCool[59] = {
  3080, 9802,
  488, 1580, 460, 560, 462, 558, 462, 558,
  464, 1602, 466, 558, 462, 558, 460, 560,
  460, 558, 462, 558, 462, 558, 436, 1610,
  430, 588, 434, 612, 462, 558, 462, 558,
  464, 558, 460, 558, 462, 556, 464, 558,
  462, 1580, 464, 558, 462, 560, 460, 558,
  460, 1584, 484, 560, 462, 558, 462, 1606,
  462
};

// 제습
uint16_t rawDry[59] = {
  3108, 9822,
  472, 1576, 434, 584, 440, 580, 438, 582,
  438, 1630, 466, 552, 466, 554, 466, 554,
  468, 552, 442, 580, 438, 608, 466, 554,
  466, 1576, 440, 582, 442, 578, 438, 1632,
  466, 1598, 470, 552, 440, 580, 468, 554,
  466, 554, 492, 532, 460, 560, 460, 580,
  440, 580, 466, 554, 440, 580, 468, 1576,
  494
};


// 선풍기 전원 토글 - SYMPHONY 0xD81
uint16_t rawFanPower[99] = {
  1238,460,1238,460,394,1326,1214,460,1236,460,394,1302,394,1326,372,1324,
  372,1324,372,1300,396,1326,1214,7852,1240,462,1236,460,394,1302,1238,458,
  1240,458,394,1326,372,1300,396,1326,370,1302,396,1302,396,1304,1236,7854,
  1238,460,1238,460,396,1302,1238,460,1238,460,394,1302,394,1302,394,1300,
  398,1300,394,1302,396,1300,1238,7854,1238,460,1238,460,394,1302,1236,460,
  1238,458,396,1324,372,1326,370,1300,396,1302,396,1302,394,1304,1236,7852,
  1238,460,1238
};

// 선풍기 상하바람 - SYMPHONY 0xDA0
uint16_t rawFanVertical[99] = {
  1238,460,1236,460,392,1306,1234,460,1236,460,394,1304,1236,460,394,1302,
  394,1302,394,1304,392,1304,392,8696,1236,460,1238,460,394,1304,1236,460,
  1238,460,394,1304,1236,460,396,1302,394,1304,392,1302,394,1304,392,8700,
  1236,460,1238,460,394,1304,1236,460,1238,460,394,1304,1236,460,394,1302,
  394,1304,394,1300,396,1302,394,8698,1236,462,1236,460,394,1304,1236,460,
  1236,460,396,1302,1236,460,394,1302,394,1302,394,1304,392,1328,370,8698,
  1236,460,1236
};

// 선풍기 좌우바람 - SYMPHONY 0xD90
uint16_t rawFanHorizontal[99] = {
  1238,460,1238,460,394,1304,1236,458,1240,484,370,1302,394,1302,1238,460,
  394,1302,394,1300,396,1304,394,8602,1238,460,1238,458,394,1302,1238,460,
  1236,458,396,1302,392,1306,1234,458,394,1302,394,1300,396,1302,394,8602,
  1238,460,1234,462,392,1300,1238,460,1238,458,394,1304,392,1302,1236,460,
  392,1302,396,1300,396,1302,394,8602,1236,462,1236,460,392,1300,1238,460,
  1236,460,394,1300,396,1300,1240,458,394,1302,396,1302,394,1304,392,8602,
  1238,462,1236
};

// 선풍기 바람세기 낮추기 - SYMPHONY 0xDC6
uint16_t rawFanSpeedDown[99] = {
  1236,460,1236,460,394,1302,1236,460,1236,462,1236,460,392,1328,368,1302,
  392,1328,1210,462,1236,460,394,8696,1234,460,1236,460,392,1304,1234,460,
  1236,460,1236,460,392,1304,392,1302,392,1304,1236,460,1236,460,392,8694,
  1234,460,1236,460,392,1304,1236,460,1236,460,1236,460,392,1304,390,1304,
  392,1328,1210,460,1236,460,394,8692,1236,462,1234,460,392,1328,1210,460,
  1236,460,1236,460,392,1326,368,1328,368,1304,1234,462,1236,460,392,8718,
  1212,460,1236
};

// 선풍기 바람세기 높이기 - SYMPHONY 0xDC3
uint16_t rawFanSpeedUp[99] = {
  1236,460,1236,460,394,1328,1212,460,1236,462,1236,460,394,1304,392,1304,
  392,1326,368,1304,1236,460,1236,7854,1238,460,1236,460,394,1304,1234,462,
  1236,460,1236,460,394,1304,392,1304,392,1328,368,1304,1234,460,1236,7852,
  1236,460,1236,460,394,1304,1236,460,1236,460,1236,460,392,1304,392,1304,
  392,1326,368,1304,1236,460,1236,7854,1236,460,1236,460,394,1304,1234,460,
  1236,460,1236,460,394,1304,392,1302,394,1326,370,1304,1234,462,1236,7852,
  1236,460,1236
};

// 선풍기 모드 변경 - SYMPHONY 0xD84
uint16_t rawFanMode[99] = {
  1346,460,1236,460,392,1326,1212,462,1234,462,392,1326,370,1326,370,1324,
  370,1326,1214,460,392,1326,370,7952,1342,462,1234,462,392,1328,1212,460,
  1236,460,392,1304,392,1326,368,1326,370,1326,1212,460,392,1326,370,7948,
  1344,462,1234,460,392,1326,1212,462,1236,460,392,1302,394,1328,368,1328,
  368,1304,1234,460,392,1328,368,7952,1342,462,1234,460,392,1328,1210,462,
  1234,462,392,1328,368,1328,368,1304,392,1304,1236,460,392,1304,390,7952,
  1344,462,1234
};

// ======================================================
// IR 송신 함수
// ======================================================

void mark(uint32_t durationUs) {
  uint32_t start = micros();

  while (micros() - start < durationUs) {
    digitalWrite(IR_SEND_PIN, IR_ON);
    delayMicroseconds(13);
    digitalWrite(IR_SEND_PIN, IR_OFF);
    delayMicroseconds(13);
  }
}

void space(uint32_t durationUs) {
  digitalWrite(IR_SEND_PIN, IR_OFF);
  delayMicroseconds(durationUs);
}

void sendRawIR(uint16_t rawData[], int length) {
  noInterrupts();

  for (int i = 0; i < length; i++) {
    if (i % 2 == 0) {
      mark(rawData[i]);
    } else {
      space(rawData[i]);
    }
  }

  digitalWrite(IR_SEND_PIN, IR_OFF);
  interrupts();
}

// ======================================================
// 전등 물리 제어
// ======================================================

void driveLightServo(bool state) {
  myservo.attach(SERVO_PIN, 500, 2400);

  if (state) {
    Serial.println("Light ON");
    myservo.write(0);
  } else {
    Serial.println("Light OFF");
    myservo.write(70);
  }

  delay(500);
  myservo.detach();
}

void applyLightState(bool newState, ChangeSource source) {
  if (lightOn == newState && source != SRC_SYSTEM) {
    publishFullState();
    return;
  }

  lightOn = newState;

  digitalWrite(LIGHT_OUT_PIN, lightOn ? HIGH : LOW);
  driveLightServo(lightOn);

  if (source != SRC_HOMEKIT) {
    updateHomeKitLight();
  }

  publishFullState();
}

void updateHomeKitLight() {
  if (homeLight != nullptr) {
    homeLight->setFromSystem(lightOn);
  }
}

// ======================================================
// 에어컨 제어
// ======================================================

void applyAirconCommand(String cmd, ChangeSource source) {
  Serial.print("Aircon command: ");
  Serial.println(cmd);

  if (cmd == "aircon_power_on") {
    sendRawIR(rawPowerOn, 59);
    airconPower = "on";
    airconMode = "cool";
  }
  else if (cmd == "aircon_power_off") {
    sendRawIR(rawPowerOff, 59);
    airconPower = "off";
    airconMode = "off";
  }
  else if (cmd == "aircon_power_cool") {
    sendRawIR(rawPowerCool, 59);
    airconPower = "on";
    airconMode = "power_cool";
  }
  else if (cmd == "aircon_dry") {
    sendRawIR(rawDry, 59);
    airconPower = "on";
    airconMode = "dry";
  }
  else {
    Serial.println("Unknown aircon command");
    return;
  }

  if (source != SRC_HOMEKIT) {
    updateHomeKitAircon();
  } else {
    // HomeKit에서 들어온 명령이어도 다른 HomeKit 스위치들과 모드 동기화 필요
    updateHomeKitAircon();
  }

  publishFullState();
}

void updateHomeKitAircon() {
  bool isPowerOn = airconPower == "on";
  bool isPowerCool = airconMode == "power_cool";
  bool isDry = airconMode == "dry";

  if (homeAirconPower != nullptr) {
    homeAirconPower->setFromSystem(isPowerOn);
  }

  if (homeAirconPowerCool != nullptr) {
    homeAirconPowerCool->setFromSystem(isPowerCool);
  }

  if (homeAirconDry != nullptr) {
    homeAirconDry->setFromSystem(isDry);
  }
}


// ======================================================
// 선풍기 제어
// ======================================================

void applyFanCommand(String cmd, ChangeSource source) {
  Serial.print("Fan command: ");
  Serial.println(cmd);

  if (cmd == "fan_power_toggle") {
    sendRawIR(rawFanPower, 99);

    if (fanPower == "on") {
      fanPower = "off";
    } else {
      // unknown 상태에서 첫 전원 명령은 켜짐으로 추정
      fanPower = "on";
    }

    fanLastAction = "power";
  }
  else if (cmd == "fan_vertical") {
    sendRawIR(rawFanVertical, 99);
    fanLastAction = "vertical";
  }
  else if (cmd == "fan_horizontal") {
    sendRawIR(rawFanHorizontal, 99);
    fanLastAction = "horizontal";
  }
  else if (cmd == "fan_speed_down") {
    sendRawIR(rawFanSpeedDown, 99);
    fanLastAction = "speed_down";
  }
  else if (cmd == "fan_speed_up") {
    sendRawIR(rawFanSpeedUp, 99);
    fanLastAction = "speed_up";
  }
  else if (cmd == "fan_mode") {
    sendRawIR(rawFanMode, 99);
    fanLastAction = "mode";
  }
  else {
    Serial.println("Unknown fan command");
    return;
  }

  updateHomeKitFan();
  publishFullState();
}

void updateHomeKitFan() {
  if (homeFanPower != nullptr) {
    homeFanPower->setFromSystem(fanPower == "on");
  }

  // 순간 버튼은 항상 OFF 상태로 유지
  if (homeFanVertical != nullptr) homeFanVertical->reset();
  if (homeFanHorizontal != nullptr) homeFanHorizontal->reset();
  if (homeFanSpeedDown != nullptr) homeFanSpeedDown->reset();
  if (homeFanSpeedUp != nullptr) homeFanSpeedUp->reset();
  if (homeFanMode != nullptr) homeFanMode->reset();
}

// ======================================================
// 온습도 센서
// ======================================================

void initSensor() {
  Wire.begin(I2C_SDA, I2C_SCL);

  if (aht.begin()) {
    sensorReady = true;
    Serial.println("AHT 온습도 센서 연결 성공");
  } else {
    sensorReady = false;
    Serial.println("AHT 온습도 센서 연결 실패");
    Serial.println("센서 모델이 AHT10/AHT20이 아니거나 배선이 다를 수 있습니다.");
  }
}

void readSensor() {
  if (!sensorReady) {
    return;
  }

  sensors_event_t humidityEvent;
  sensors_event_t tempEvent;

  aht.getEvent(&humidityEvent, &tempEvent);

  currentTemperature = tempEvent.temperature;
  currentHumidity = humidityEvent.relative_humidity;

  Serial.print("Temperature: ");
  Serial.print(currentTemperature);
  Serial.print(" C, Humidity: ");
  Serial.print(currentHumidity);
  Serial.println(" %");
}

void updateHomeKitSensor() {
  if (homeTempSensor != nullptr) {
    homeTempSensor->setFromSystem(currentTemperature);
  }

  if (homeHumiditySensor != nullptr) {
    homeHumiditySensor->setFromSystem(currentHumidity);
  }
}

// ======================================================
// MQTT 상태 전송
// ======================================================

void publishFullState() {
  readSensor();
  updateHomeKitSensor();

  String json = "{";

  json += "\"online\":true,";

  json += "\"light\":{";
  json += "\"power\":\"";
  json += lightOn ? "on" : "off";
  json += "\"},";

  json += "\"aircon\":{";
  json += "\"power\":\"";
  json += airconPower;
  json += "\",";
  json += "\"mode\":\"";
  json += airconMode;
  json += "\"},";

  json += "\"fan\":{";
  json += "\"power\":\"";
  json += fanPower;
  json += "\",";
  json += "\"lastAction\":\"";
  json += fanLastAction;
  json += "\"},";

  json += "\"sensor\":{";

  json += "\"temperature\":";
  if (!isnan(currentTemperature)) {
    json += String(currentTemperature, 1);
  } else {
    json += "null";
  }

  json += ",";

  json += "\"humidity\":";
  if (!isnan(currentHumidity)) {
    json += String(currentHumidity, 1);
  } else {
    json += "null";
  }

  json += "}";

  json += "}";

  if (mqtt.connected()) {
    mqtt.publish(TOPIC_STATE, json.c_str(), true);
  }

  Serial.print("Published state: ");
  Serial.println(json);
}

// ======================================================
// MQTT 명령 처리
// ======================================================

void handleMqttCommand(String cmd) {
  Serial.print("MQTT command: ");
  Serial.println(cmd);

  if (cmd == "light_on") {
    applyLightState(true, SRC_MQTT);
  }
  else if (cmd == "light_off") {
    applyLightState(false, SRC_MQTT);
  }
  else if (cmd == "light_toggle") {
    applyLightState(!lightOn, SRC_MQTT);
  }
  else if (
    cmd == "aircon_power_on" ||
    cmd == "aircon_power_off" ||
    cmd == "aircon_power_cool" ||
    cmd == "aircon_dry"
  ) {
    applyAirconCommand(cmd, SRC_MQTT);
  }
  else if (
    cmd == "fan_power_toggle" ||
    cmd == "fan_vertical" ||
    cmd == "fan_horizontal" ||
    cmd == "fan_speed_down" ||
    cmd == "fan_speed_up" ||
    cmd == "fan_mode"
  ) {
    applyFanCommand(cmd, SRC_MQTT);
  }
  else if (cmd == "state_request") {
    publishFullState();
  }
  else {
    Serial.println("Unknown MQTT command");
  }
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String message = "";

  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  if (String(topic) == TOPIC_CMD) {
    handleMqttCommand(message);
  }
}

void ensureMQTT() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (mqtt.connected()) {
    return;
  }

  unsigned long now = millis();

  if (now - lastMqttConnectAttempt < MQTT_RETRY_INTERVAL) {
    return;
  }

  lastMqttConnectAttempt = now;

  Serial.print("MQTT connecting... ");

  if (mqtt.connect(MQTT_CLIENT_ID)) {
    Serial.println("connected");

    mqtt.subscribe(TOPIC_CMD);
    mqtt.publish(TOPIC_AVAILABILITY, "online", true);
    publishFullState();
  } else {
    Serial.print("failed, rc=");
    Serial.println(mqtt.state());
  }
}

// ======================================================
// 버튼 처리
// ======================================================

void handleLocalButton() {
  int reading = digitalRead(BTN_PIN);

  if (reading != lastBtnRead) {
    lastDebounceTime = millis();
  }

  if ((millis() - lastDebounceTime) > debounceMs) {
    if (reading != stableBtnState) {
      stableBtnState = reading;

      if (stableBtnState == LOW) {
        applyLightState(!lightOn, SRC_BUTTON);
      }
    }
  }

  lastBtnRead = reading;
}

// ======================================================
// setup / loop
// ======================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(INNER_LED_PIN, OUTPUT);
  digitalWrite(INNER_LED_PIN, LOW);

  pinMode(LIGHT_OUT_PIN, OUTPUT);
  digitalWrite(LIGHT_OUT_PIN, LOW);

  pinMode(BTN_PIN, INPUT_PULLUP);

  pinMode(IR_SEND_PIN, OUTPUT);
  digitalWrite(IR_SEND_PIN, IR_OFF);

  myservo.setPeriodHertz(50);
  myservo.attach(SERVO_PIN, 500, 2400);
  myservo.write(0);
  delay(300);
  myservo.detach();

  initSensor();

  homeSpan.setPairingCode("63163163");

  // 코드에 WiFi를 직접 넣는 방식.
  // 싫으면 아래 줄을 지우고 HomeSpan CLI의 W 명령으로 WiFi 설정.
  homeSpan.setWifiCredentials(WIFI_SSID, WIFI_PASSWORD);

  homeSpan.begin(Category::Bridges, "방 제어기");

  // 액세서리 1: 전등
  new SpanAccessory();
    new Service::AccessoryInformation();
      new Characteristic::Name("불스위치");
      new Characteristic::Manufacturer("DIY");
      new Characteristic::SerialNumber("ROOM-LIGHT-001");
      new Characteristic::Model("ESP32 Servo Light");
      new Characteristic::FirmwareRevision("1.0");
      new Characteristic::Identify();
    homeLight = new HomeLightService(LIGHT_OUT_PIN);

  // 액세서리 2: 에어컨
  new SpanAccessory();
    new Service::AccessoryInformation();
      new Characteristic::Name("에어컨");
      new Characteristic::Manufacturer("DIY");
      new Characteristic::SerialNumber("ROOM-AIRCON-001");
      new Characteristic::Model("ESP32 IR Aircon");
      new Characteristic::FirmwareRevision("1.0");
      new Characteristic::Identify();
    homeAirconPower = new AirconPowerService();
    homeAirconPowerCool = new AirconPowerCoolService();
    homeAirconDry = new AirconDryService();

  // 액세서리 3: 선풍기
  new SpanAccessory();
    new Service::AccessoryInformation();
      new Characteristic::Name("선풍기");
      new Characteristic::Manufacturer("DIY");
      new Characteristic::SerialNumber("ROOM-FAN-001");
      new Characteristic::Model("ESP32 IR Fan");
      new Characteristic::FirmwareRevision("1.0");
      new Characteristic::Identify();
    homeFanPower = new FanPowerService();
    homeFanVertical = new FanMomentaryService("선풍기 상하바람", "fan_vertical");
    homeFanHorizontal = new FanMomentaryService("선풍기 좌우바람", "fan_horizontal");
    homeFanSpeedDown = new FanMomentaryService("선풍기 풍량 낮추기", "fan_speed_down");
    homeFanSpeedUp = new FanMomentaryService("선풍기 풍량 높이기", "fan_speed_up");
    homeFanMode = new FanMomentaryService("선풍기 모드 변경", "fan_mode");

  // 액세서리 4: 온습도
  new SpanAccessory();
    new Service::AccessoryInformation();
      new Characteristic::Name("방 온습도");
      new Characteristic::Manufacturer("DIY");
      new Characteristic::SerialNumber("ROOM-SENSOR-001");
      new Characteristic::Model("AHT I2C Sensor");
      new Characteristic::FirmwareRevision("1.0");
      new Characteristic::Identify();
    homeTempSensor = new HomeTempSensorService();
    homeHumiditySensor = new HomeHumiditySensorService();

  mqtt.setServer(MQTT_SERVER, MQTT_PORT);
  mqtt.setCallback(mqttCallback);

  updateHomeKitLight();
  updateHomeKitAircon();
  updateHomeKitFan();

  Serial.println("ESP32 HomeKit + MQTT + Light + Aircon + Fan + Sensor Ready");
}

void loop() {
  homeSpan.poll();

  ensureMQTT();

  if (mqtt.connected()) {
    mqtt.loop();
  }

  handleLocalButton();

  unsigned long now = millis();

  if (now - lastSensorPublish >= SENSOR_PUBLISH_INTERVAL) {
    lastSensorPublish = now;
    publishFullState();
  }
}