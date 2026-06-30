/*
#####################################################################################
  Версия 4, добавлен звук, но с костылями, сейчас реализованна звуковая и webui часть
#####################################################################################
*/
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include "SoftwareSerial.h"
#include "DFRobotDFPlayerMini.h"
#include <math.h>


#define rxPin D1
#define txPin D2

ESP8266WebServer server(80);

// ========== КОНФИГУРАЦИЯ ПИНОВ ==========
#define MOTOR_ENA D3   // ШИМ (скорость)
#define MOTOR_IN1 D4   // Направление
#define MOTOR_IN2 D5   // Направление



// Общие состояния
bool isActive = false;
float sliderValue = 0.0;
String lastAction = "";
int revers = 1;

// Переменные для мотора
int motorSpeed = 0;
int motorDirection = 1;

// Состояния кнопок
bool f1_pressed = false;   // toggle
bool f2_pressed = false;   // hold
bool f3_pressed = false;   // hold
bool f4_pressed = false;   // hold
bool f5_pressed = false;   // toggle (с фиксацией)

// ===== Логика плеера =====
const unsigned long SLIDER_STABLE_DELAY = 5000;   // 5 сек до 004
const unsigned long F1_TO_010_DELAY = 8000;       // 8 сек: 008 -> 010
const unsigned long TRACK5_HOLD_MS = 900;         // короткое удержание 005
const unsigned long RESUME_GUARD_MS = 180;        // защита после release F2-F4
const float FLOAT_EPS = 0.01f;

unsigned long f1StartTime = 0;
bool f1SequenceActive = false;
bool f1SwitchedTo010 = false;

float lastSliderValueTracked = 0.0f;
unsigned long sliderLastChangeTime = 0;
unsigned long track5HoldUntil = 0;

// Override F2/F3/F4
bool overrideActive = false;
int overrideTrack = 0;
unsigned long resumeGuardUntil = 0;

// Текущее состояние вывода в DFPlayer (антидребезг команд)
int currentTrack = 0;      // 0 = ничего
bool currentLoop = false;

//---------часть настройки и переменные mp3 модуля---------------
SoftwareSerial mySoftwareSerial(rxPin, txPin);
DFRobotDFPlayerMini myDFPlayer;
String line;
char command;
int pause = 0;
int repeat = 0;

void playTrackSmart(int track, bool loopMode) {
  if (track <= 0) return;
  if (currentTrack == track && currentLoop == loopMode) return;

  myDFPlayer.stop();
  if (loopMode) myDFPlayer.loop(track);
  else myDFPlayer.play(track);

  currentTrack = track;
  currentLoop = loopMode;
}

void stopTrackSmart() {
  if (currentTrack != 0) {
    myDFPlayer.stop();
    currentTrack = 0;
    currentLoop = false;
  }
}

void handleRoot();
void handleInfo();
void handleSet();
void mp3control();
void mp3controlSerial();
void menu_options();
void printDetail(uint8_t type, int value);

// ========== ФУНКЦИИ УПРАВЛЕНИЯ МОТОРОМ ==========
void motorBegin() {
    pinMode(MOTOR_ENA, OUTPUT);
    pinMode(MOTOR_IN1, OUTPUT);
    pinMode(MOTOR_IN2, OUTPUT);
    
    digitalWrite(MOTOR_IN1, LOW);
    digitalWrite(MOTOR_IN2, LOW);
    analogWrite(MOTOR_ENA, 0);
}

void motorStop() {
    digitalWrite(MOTOR_IN1, LOW);
    digitalWrite(MOTOR_IN2, LOW);
    analogWrite(MOTOR_ENA, 0);
    motorSpeed = 0;
}

void motorSet(int speed, int direction) {
    // Ограничиваем скорость
    if (speed < 0) speed = 0;
    if (speed > 255) speed = 255;
    
    if (speed == 0) {
        motorStop();
        return;
    }
    
    if (direction == 1) {  // Вперед
        digitalWrite(MOTOR_IN1, HIGH);
        digitalWrite(MOTOR_IN2, LOW);
    } else if (direction == -1) {  // Назад
        digitalWrite(MOTOR_IN1, LOW);
        digitalWrite(MOTOR_IN2, HIGH);
    } else {
        motorStop();
        return;
    }
    
    analogWrite(MOTOR_ENA, speed);
    motorSpeed = speed;
    motorDirection = direction;
}

void motorUpdate(float slider, int dir, bool active) {
    if (!active) {
        motorStop();
        return;
    }
    
    // Ограничиваем значения
    if (slider < 0) slider = 0;
    if (slider > 3) slider = 3;
    
    if (dir != 1 && dir != -1) dir = 1;
    
    // Преобразуем 0-3 в ШИМ 0-255
    int pwmValue = (int)(slider * 85);  // 3 * 85 = 255
    if (pwmValue > 255) pwmValue = 255;
    
    motorSet(pwmValue, dir);
}

// ========== СЛУЖЕБНЫЕ ФУНКЦИИ ==========
void printStatus() {
    Serial.println("=== MOTOR STATUS ===");
    Serial.print("Active: ");
    Serial.println(isActive ? "ON" : "OFF");
    Serial.print("Speed (0-3): ");
    Serial.println(sliderValue);
    Serial.print("Direction: ");
    Serial.println(revers == 1 ? "Forward" : "Backward");
    Serial.print("PWM Value: ");
    Serial.println(motorSpeed);
    Serial.println("===================");
}

void motorcontroller(){
     // Обновляем состояние мотора
    motorUpdate(sliderValue, revers, isActive);
    
    // Обработка команд через Serial
    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();
        
        if (cmd.startsWith("speed:")) {
            sliderValue = cmd.substring(6).toFloat();
            if (sliderValue < 0) sliderValue = 0;
            if (sliderValue > 3) sliderValue = 3;
            Serial.print("Speed set to: ");
            Serial.println(sliderValue);
        }
        else if (cmd.startsWith("dir:")) {
            revers = cmd.substring(4).toInt();
            if (revers != 1 && revers != -1) revers = 1;
            Serial.print("Direction set to: ");
            Serial.println(revers == 1 ? "Forward" : "Backward");
        }
        else if (cmd.startsWith("active:")) {
            isActive = cmd.substring(7).toInt() == 1;
            Serial.print("Active set to: ");
            Serial.println(isActive ? "ON" : "OFF");
        }
        else if (cmd == "status") {
            printStatus();
        }
    }
    
    // Авто-статус каждые 3 секунды
    static unsigned long lastPrint = 0;
    if (millis() - lastPrint > 3000) {
        printStatus();
        lastPrint = millis();
    }
    
    delay(10);
}


void setup() {
  pinMode(rxPin, INPUT);
  pinMode(txPin, OUTPUT);
  Serial.begin(115200);
  pinMode(3, OUTPUT);

  // Настройка точки доступа
  WiFi.softAP("UZDControl", "12345678");
  Serial.println();
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());
  mySoftwareSerial.begin(9600);

  // Обработчики HTTP-запросов
  server.on("/", handleRoot);
  server.on("/info", handleInfo);
  server.on("/set", handleSet);

  server.begin();
  Serial.println("HTTP сервер запущен");

  motorBegin();

  //------мп3 запуск------------------
  Serial.println();
  Serial.println(F("DFRobot DFPlayer Mini"));
  Serial.println(F("Initializing DFPlayer module ... Wait!"));

  if (!myDFPlayer.begin(mySoftwareSerial)) {
    Serial.println(F("Not initialized:"));
    Serial.println(F("1. Check the DFPlayer Mini connections"));
    Serial.println(F("2. Insert an SD card"));
    while (true);
  }

  Serial.println();
  Serial.println(F("DFPlayer Mini module initialized!"));
  myDFPlayer.setTimeOut(500);
  myDFPlayer.volume(25);
  myDFPlayer.EQ(0);

  // Инициализация таймеров логики
  lastSliderValueTracked = sliderValue;
  sliderLastChangeTime = millis();
  track5HoldUntil = 0;
  resumeGuardUntil = 0;

  menu_options();
}


void loop() {
  server.handleClient();
  //mp3controlSerial();
  mp3control();
  motorcontroller();
  if (f1_pressed){}
  else{
   myDFPlayer.pause();
  }
}

// Главная страница
void handleRoot() {
  String html = R"=====(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
  <title>UZD Control</title>
  <style>
    :root {
      --main-color: #4CAF50;
      --accent-color: #2E7D32;
      --error-color: #D32F2F;
      --bg-dark: #121212;
      --bg-light: #1E1E1E;
      --text-primary: #E0E0E0;
    }
    body {
      background-color: var(--bg-dark);
      color: var(--text-primary);
      font-family: Arial, sans-serif;
      margin: 0;
      padding: 0;
      display: flex;
      flex-direction: column;
      height: 100vh;
      aspect-ratio: 9/16;
      max-width: 500px;
      margin: 0 auto;
    }
    .header {
      text-align: center;
      padding: 15px;
      background-color: var(--bg-light);
      margin-bottom: 10px;
      position: relative;
      box-shadow: 0 2px 5px rgba(0,0,0,0.3);
    }
    .settings-icon {
      position: absolute;
      right: 20px;
      top: 50%;
      transform: translateY(-50%);
      color: var(--main-color);
      font-size: 24px;
      text-decoration: none;
    }
    .control-panel {
      display: flex;
      flex: 1;
      padding: 0 15px;
      gap: 15px;
    }
    .left-section {
      display: flex;
      flex-direction: column;
      width: 45%;
      gap: 15px;
    }
    .slider-section {
      width: 55%;
      display: flex;
      flex-direction: column;
      align-items: center;
      justify-content: center;
    }
    .slider-value-display {
      width: 70px;
      height: 40px;
      background-color: var(--bg-light);
      border: 2px solid var(--main-color);
      border-radius: 6px;
      display: flex;
      justify-content: center;
      align-items: center;
      margin-bottom: 15px;
      font-size: 20px;
      font-weight: bold;
      color: var(--main-color);
    }
    .slider-wrapper {
      position: relative;
      height: 280px;
      width: 70px;
      margin: 15px 0;
    }
    .slider-track {
      position: absolute;
      width: 100%;
      height: 100%;
      background-color: #333;
      border-radius: 8px;
      border: 2px solid #555;
      overflow: hidden;
    }
    .slider-fill {
      position: absolute;
      bottom: 0;
      width: 100%;
      height: )=====";

  float initialPercent = (sliderValue / 3.0) * 100;
  html += String(initialPercent, 0);

  html += R"=====(%;
      background: linear-gradient(to top, #1B5E20, #4CAF50);
      z-index: 1;
      transition: height 0.15s;
    }
    .roco-slider {
      -webkit-appearance: slider-vertical;
      width: 100%;
      height: 100%;
      background: transparent;
      outline: none;
      position: absolute;
      z-index: 2;
      cursor: pointer;
    }
    .roco-slider::-webkit-slider-thumb {
      -webkit-appearance: none;
      width: 70px;
      height: 40px;
      background: transparent;
      cursor: pointer;
      opacity: 0;
    }
    .slider-marks {
      position: absolute;
      right: -30px;
      top: 0;
      height: 100%;
      display: flex;
      flex-direction: column;
      justify-content: space-between;
      z-index: 0;
    }
    .mark {
      width: 20px;
      height: 20px;
      display: flex;
      align-items: center;
      justify-content: center;
      font-size: 14px;
      color: var(--text-primary);
      font-weight: bold;
    }
    .roco-button {
      padding: 0;
      width: 100%;
      height: 60px;
      background-color: var(--bg-light);
      color: var(--text-primary);
      border: 2px solid var(--main-color);
      border-radius: 6px;
      font-size: 18px;
      font-weight: bold;
      cursor: pointer;
      transition: all 0.2s;
      text-align: center;
      display: flex;
      align-items: center;
      justify-content: center;
    }
    .roco-button:hover {
      background-color: var(--main-color);
      color: #FFF;
    }
    .roco-button.active {
      background-color: var(--main-color);
      color: #FFF;
    }
    .roco-button.stop {
      border-color: var(--error-color);
      margin-top: 10px;
    }
    .roco-button.stop:hover {
      background-color: var(--error-color);
    }
    .checkbox-container {
      display: flex;
      align-items: center;
      height: 60px;
      margin-bottom: 10px;
      justify-content: center;
    }
    .roco-checkbox {
      -webkit-appearance: none;
      width: 30px;
      height: 30px;
      background-color: var(--bg-light);
      border: 2px solid var(--main-color);
      border-radius: 6px;
      position: relative;
      cursor: pointer;
      flex-shrink: 0;
    }
    .roco-checkbox:checked {
      background-color: var(--main-color);
    }
    .roco-checkbox:checked::after {
      content: "✓";
      position: absolute;
      color: white;
      font-size: 22px;
      font-weight: bold;
      left: 6px;
      top: -1px;
    }
    .checkbox-label {
      display: none;
    }
    .button-row {
      display: flex;
      gap: 10px;
    }
    .button-row .roco-button {
      flex: 1;
    }
    .slider-stop-container {
      display: flex;
      flex-direction: column;
      align-items: center;
    }
    .direction-control {
      display: flex;
      justify-content: center;
      gap: 20px;
      margin: 10px 0;
    }
    .direction-btn {
      width: 60px;
      height: 50px;
      background-color: var(--bg-light);
      border: 2px solid var(--main-color);
      border-radius: 8px;
      color: var(--main-color);
      font-size: 32px;
      font-weight: bold;
      cursor: pointer;
      display: flex;
      align-items: center;
      justify-content: center;
      transition: all 0.2s;
    }
    .direction-btn:hover {
      background-color: var(--main-color);
      color: #FFF;
    }
    .direction-btn.active {
      background-color: var(--main-color);
      color: #FFF;
    }
    .f-buttons {
      display: flex;
      flex-direction: column;
      gap: 10px;
      margin-bottom: 10px;
    }
  </style>
</head>
<body>
  <div class="header">
    <h2>UZD CONTROL</h2>
    <a href="/info" class="settings-icon">info</a>
  </div>
  <div class="control-panel">
    <div class="left-section">
      <div class="checkbox-container">
        <input type="checkbox" class="roco-checkbox" id="check" )=====";

  if (isActive) html += "checked";

  html += R"=====( onclick="sendData('check', this.checked)">
        <label for="check" class="checkbox-label"></label>
      </div>

      <div class="f-buttons">
        <div class="button-row">
          <button class="roco-button" id="btn_f1" onclick="toggleButton('f1')">F1</button>
          <button class="roco-button" id="btn_f5" onclick="toggleButton('f5')">F5 (005 loop)</button>
        </div>
        <div class="button-row">
          <button class="roco-button" id="btn_f2"
            onmousedown="pressButton('f2')"
            onmouseup="releaseButton('f2')"
            ontouchstart="pressButton('f2')"
            ontouchend="releaseButton('f2')"
            oncontextmenu="return false;">F2 (001)</button>
          <button class="roco-button" id="btn_f3"
            onmousedown="pressButton('f3')"
            onmouseup="releaseButton('f3')"
            ontouchstart="pressButton('f3')"
            ontouchend="releaseButton('f3')"
            oncontextmenu="return false;">F3 (002)</button>
          <button class="roco-button" id="btn_f4"
            onmousedown="pressButton('f4')"
            onmouseup="releaseButton('f4')"
            ontouchstart="pressButton('f4')"
            ontouchend="releaseButton('f4')"
            oncontextmenu="return false;">F4 (003)</button>
        </div>
      </div>
    </div>

    <div class="slider-section">
      <div class="slider-stop-container">
        <div class="slider-value-display" id="sliderValue">)=====";

  html += String(sliderValue, 1);

  html += R"=====(</div>
        <div class="slider-wrapper">
          <div class="slider-track">
            <div class="slider-fill" id="sliderFill"></div>
          </div>
          <input type="range" min="0" max="3" step="0.1" value=")=====";

  html += String(sliderValue, 1);

  html += R"=====(" class="roco-slider" id="slider" oninput="updateSlider(this.value)">
          <div class="slider-marks">
            <div class="mark">3</div>
            <div class="mark">2</div>
            <div class="mark">1</div>
            <div class="mark">0</div>
          </div>
        </div>

        <div class="direction-control">
          <button class="direction-btn" id="dir_left" onclick="setDirection(-1)"><</button>
          <button class="direction-btn" id="dir_right" onclick="setDirection(1)">></button>
        </div>

        <button class="roco-button stop" onclick="resetSlider()">STOP</button>
      </div>
    </div>
  </div>
  <script>
    const slider = document.getElementById('slider');
    const sliderFill = document.getElementById('sliderFill');

    let f1State = )=====";
  html += (f1_pressed ? "true" : "false");
  html += R"=====(;
    let f5State = )=====";
  html += (f5_pressed ? "true" : "false");
  html += R"=====(;
    let currentDirection = )=====";
  html += String(revers);
  html += R"=====(;

    function initButtons() {
      updateButtonStyle('btn_f1', f1State);
      updateButtonStyle('btn_f5', f5State);
      updateButtonStyle('dir_right', currentDirection === 1);
      updateButtonStyle('dir_left', currentDirection === -1);
    }

    function updateButtonStyle(btnId, isActive) {
      const btn = document.getElementById(btnId);
      if (isActive) btn.classList.add('active');
      else btn.classList.remove('active');
    }

    function sendData(type, value) {
      const xhr = new XMLHttpRequest();
      xhr.open('GET', '/set?' + type + '=' + encodeURIComponent(value), true);
      xhr.send();
    }

    function updateSlider(value) {
      document.getElementById('sliderValue').textContent = parseFloat(value).toFixed(1);
      const percent = (value / 3) * 100;
      sliderFill.style.height = percent + '%';
      sendData('slider', value);
    }

    function resetSlider() {
      slider.value = 0;
      updateSlider(0);
      sendData('btn', 'stop');
    }

    function toggleButton(btn) {
      if (btn === 'f1') {
        f1State = !f1State;
        updateButtonStyle('btn_f1', f1State);
        sendData('f1', f1State ? '1' : '0');
      } else if (btn === 'f5') {
        f5State = !f5State;
        updateButtonStyle('btn_f5', f5State);
        sendData('f5', f5State ? '1' : '0');
      }
    }

    function pressButton(btn) {
      if (btn === 'f2') sendData('f2', '1');
      else if (btn === 'f3') sendData('f3', '1');
      else if (btn === 'f4') sendData('f4', '1');
    }

    function releaseButton(btn) {
      if (btn === 'f2') sendData('f2', '0');
      else if (btn === 'f3') sendData('f3', '0');
      else if (btn === 'f4') sendData('f4', '0');
    }

    function setDirection(dir) {
      currentDirection = dir;
      updateButtonStyle('dir_right', dir === 1);
      updateButtonStyle('dir_left', dir === -1);
      sendData('revers', dir.toString());
    }

    document.addEventListener('contextmenu', function(e) {
      if (e.target.id === 'btn_f2' || e.target.id === 'btn_f3' || e.target.id === 'btn_f4') {
        e.preventDefault();
      }
    });

    updateSlider(slider.value);
    initButtons();
  </script>
</body>
</html>
)=====";

  server.send(200, "text/html", html);
}

// Информационная страница
void handleInfo() {
  String html = R"=====(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Device Info</title>
  <style>
    body {
      background-color: #121212;
      color: #E0E0E0;
      font-family: Arial, sans-serif;
      margin: 0;
      padding: 20px;
    }
    .info-container {
      max-width: 400px;
      margin: 0 auto;
      padding: 20px;
      background-color: #1E1E1E;
      border-radius: 10px;
      border: 2px solid #4CAF50;
      text-align: center;
    }
    .info-title {
      color: #4CAF50;
      margin-bottom: 20px;
    }
    .info-item {
      margin: 15px 0;
      font-size: 18px;
    }
    .back-link {
      display: inline-block;
      margin-top: 20px;
      color: #4CAF50;
      text-decoration: none;
      font-size: 18px;
    }
  </style>
</head>
<body>
  <div class="info-container">
    <h2 class="info-title">Device Information</h2>
    <div class="info-item">IP Address: )=====";

  html += WiFi.softAPIP().toString();

  html += R"=====(</div>
    <div class="info-item">MAC Address: )=====";

  html += WiFi.softAPmacAddress();

  html += R"=====(</div>
    <a href="/" class="back-link"><- Back to Control</a>
  </div>
</body>
</html>
)=====";

  server.send(200, "text/html", html);
}

// Обработчик установки значений
void handleSet() {
  if (server.hasArg("check")) {
    isActive = server.arg("check") == "true";
    Serial.print("Active Mode: ");
    Serial.println(isActive ? "ON" : "OFF");
  }

  if (server.hasArg("slider")) {
    sliderValue = server.arg("slider").toFloat();
    Serial.print("Slider Value: ");
    Serial.println(sliderValue);
  }

  if (server.hasArg("btn")) {
    lastAction = server.arg("btn");
    Serial.print("Action: ");
    Serial.println(lastAction);

    if (lastAction == "stop") {
      sliderValue = 0.0;
      Serial.println("Slider reset to 0");
    }
  }

  if (server.hasArg("f1")) {
    f1_pressed = (server.arg("f1") == "1");
    Serial.print("F1: ");
    Serial.println(f1_pressed ? "ON" : "OFF");
  }

  if (server.hasArg("f2")) {
    f2_pressed = (server.arg("f2") == "1");
    Serial.print("F2: ");
    Serial.println(f2_pressed ? "PRESSED" : "RELEASED");
  }

  if (server.hasArg("f3")) {
    f3_pressed = (server.arg("f3") == "1");
    Serial.print("F3: ");
    Serial.println(f3_pressed ? "PRESSED" : "RELEASED");
  }

  if (server.hasArg("f4")) {
    f4_pressed = (server.arg("f4") == "1");
    Serial.print("F4: ");
    Serial.println(f4_pressed ? "PRESSED" : "RELEASED");
  }

  if (server.hasArg("f5")) {
    f5_pressed = (server.arg("f5") == "1");
    Serial.print("F5: ");
    Serial.println(f5_pressed ? "ON" : "OFF");
  }

  if (server.hasArg("revers")) {
    revers = server.arg("revers").toInt();
    Serial.print("Direction changed to: ");
    if (revers == 1) Serial.println("RIGHT/FORWARD (1)");
    else if (revers == -1) Serial.println("LEFT/BACKWARD (-1)");
    else Serial.println("UNKNOWN");
  }

  server.send(200, "text/plain", "OK");
}

// ===== Основная функция логики плеера =====
void mp3control() {
  unsigned long now = millis();

  bool sliderChanged = fabsf(sliderValue - lastSliderValueTracked) > FLOAT_EPS;
  bool sliderIncreased = sliderValue > (lastSliderValueTracked + FLOAT_EPS);

  if (sliderChanged) {
    lastSliderValueTracked = sliderValue;
    sliderLastChangeTime = now;
  }

  if (f2_pressed){
    delay(100);
    playTrackSmart(1, false);
    delay(1000);
    playTrackSmart(10, true);
  }
  if (f3_pressed){
    playTrackSmart(2, false);
    delay(1000);
    playTrackSmart(10, true);
  }
  if (f4_pressed){
    playTrackSmart(3, false);
    delay(1000);
    playTrackSmart(10, true);
  }
/*
  // 1) Приоритет F2/F3/F4 (hold кнопки 001, 002, 003) - такой же возврат как у F5
  int requestedOverrideTrack = 0;
  if (f2_pressed)
    requestedOverrideTrack = 1;      // F2 -> 001
  if (f3_pressed) 
    requestedOverrideTrack = 2; // F3 -> 002
  if (f4_pressed) 
    requestedOverrideTrack = 3; // F4 -> 003

  if (requestedOverrideTrack > 0) {
    if (!overrideActive) {
      overrideActive = true;
    }

    if (overrideTrack != requestedOverrideTrack) {
      overrideTrack = requestedOverrideTrack;
      playTrackSmart(overrideTrack, false);
      Serial.print("Override track: ");
      Serial.println(overrideTrack);
    }
    return;
  }

  // Release override - возврат на 010 (как у F5)
  if (overrideActive) {
    overrideActive = false;
    overrideTrack = 0;
    
    playTrackSmart(10, true);  // Всегда возвращаемся на 010 loop
    Serial.println("Override release -> resume 010 loop");
    
    resumeGuardUntil = now + RESUME_GUARD_MS;
    return;
  }
*/
  if (now < resumeGuardUntil) return;

  // 1.5) F5 - toggle кнопка 005 LOOP
  if (f5_pressed) {
    playTrackSmart(5, true);  // 005 в режиме LOOP
    Serial.println("F5 ON: play 005 loop");
    return;  // Важно: return здесь, чтобы не продолжать обработку
  } else if (currentTrack == 5 && !f5_pressed) {
    // Если F5 выключена, а играет 005 - возврат на 010
    playTrackSmart(10, true);
    Serial.println("F5 OFF -> resume 010 loop");
  }

  // 2) F1: 008 (8с) -> 010 loop
  if (f1_pressed) {
    if (!f1SequenceActive) {
      f1SequenceActive = true;
      f1SwitchedTo010 = false;
      f1StartTime = now;
      playTrackSmart(8, false);
      Serial.println("F1 start: 008");
      return;
    }

    if (!f1SwitchedTo010 && (now - f1StartTime >= F1_TO_010_DELAY)) {
      f1SwitchedTo010 = true;
      playTrackSmart(10, true);
      Serial.println("F1 switch: 010 loop");
      return;
    }

    return;
  } else {
    f1SequenceActive = false;
    f1SwitchedTo010 = false;
  }

  // 3) Слайдер
  if (sliderValue <= FLOAT_EPS) {
    playTrackSmart(8, true); // slider=0 -> 008 loop
    return;
  }

  if (sliderChanged && sliderIncreased) {
    playTrackSmart(5, false); // при повышении -> 005
    track5HoldUntil = now + TRACK5_HOLD_MS;
    Serial.println("Slider increased: 005");
    return;
  }

  if (currentTrack == 5 && now < track5HoldUntil) return;

  if (now - sliderLastChangeTime >= SLIDER_STABLE_DELAY) {
    playTrackSmart(4, true); // стабильность 5с -> 004 loop
    return;
  }

  
  stopTrackSmart();
}

void printDetail(uint8_t type, int value) {
  switch (type) {
    case TimeOut:
      Serial.println(F("Time Out!"));
      break;
    case WrongStack:
      Serial.println(F("Stack Wrong!"));
      break;
    case DFPlayerCardInserted:
      Serial.println(F("Card Inserted!"));
      break;
    case DFPlayerCardRemoved:
      Serial.println(F("Card Removed!"));
      break;
    case DFPlayerCardOnline:
      Serial.println(F("Card Online!"));
      break;
    case DFPlayerUSBInserted:
      Serial.println("USB Inserted!");
      break;
    case DFPlayerUSBRemoved:
      Serial.println("USB Removed!");
      break;
    case DFPlayerPlayFinished:
      Serial.print(F("Number:"));
      Serial.print(value);
      Serial.println(F(" Play Finished!"));
      break;
    case DFPlayerError:
      Serial.print(F("DFPlayerError:"));
      switch (value) {
        case Busy:
          Serial.println(F("Card not found"));
          break;
        case Sleeping:
          Serial.println(F("Sleeping"));
          break;
        case SerialWrongStack:
          Serial.println(F("Get Wrong Stack"));
          break;
        case CheckSumNotMatch:
          Serial.println(F("Check Sum Not Match"));
          break;
        case FileIndexOut:
          Serial.println(F("File Index Out of Bound"));
          break;
        case FileMismatch:
          Serial.println(F("Cannot Find File"));
          break;
        case Advertise:
          Serial.println(F("In Advertise"));
          break;
        default:
          break;
      }
      break;
    default:
      break;
  }
}

void mp3controlSerial() {
  while (Serial.available() > 0) {
    command = Serial.peek();
    line = Serial.readStringUntil('\n');

    if ((command >= '1') && (command <= '9')) {
      Serial.print("Music reproduction ");
      Serial.println(command);
      command = command - 48;
      myDFPlayer.play(command);
      menu_options();
    }

    if (command == 'f') {
      int indexF = line.indexOf('f');
      int indexS = line.indexOf('s');
      if (indexF != -1 && indexS != -1 && indexF < indexS) {
        int folder = line.substring(indexF + 1, indexS).toInt();
        int song = line.substring(indexS + 1).toInt();
        Serial.print("From folder: ");
        Serial.print(folder);
        Serial.print(", playing song: ");
        Serial.println(song);
        myDFPlayer.playFolder(folder, song);
      } else {
        Serial.println("Incomplete 'f' command. Specify both folder and song numbers.");
      }
      menu_options();
    }

    if (command == 's') {
      myDFPlayer.stop();
      Serial.println("Music Stopped!");
      menu_options();
    }

    if (command == 'p') {
      pause = !pause;
      if (pause == 0) {
        Serial.println("Continue...");
        myDFPlayer.start();
      } else {
        Serial.println("Music Paused!");
        myDFPlayer.pause();
      }
      menu_options();
    }

    if (command == 'r') {
      repeat = !repeat;
      if (repeat == 1) {
        myDFPlayer.enableLoop();
        Serial.println("Repeat mode enabled.");
      } else {
        myDFPlayer.disableLoop();
        Serial.println("Repeat mode disabled.");
      }
      menu_options();
    }

    if (command == 'v') {
      int myVolume = line.substring(1).toInt();
      if (myVolume >= 0 && myVolume <= 30) {
        myDFPlayer.volume(myVolume);
        Serial.print("Current Volume:");
        Serial.println(myDFPlayer.readVolume());
      } else {
        Serial.println("Invalid volume level, choose a number between 0-30.");
      }
      menu_options();
    }

    if (command == '+') {
      myDFPlayer.volumeUp();
      Serial.print("Current Volume:");
      Serial.println(myDFPlayer.readVolume());
      menu_options();
    }

    if (command == '-') {
      myDFPlayer.volumeDown();
      Serial.print("Current Volume:");
      Serial.println(myDFPlayer.readVolume());
      menu_options();
    }

    if (command == '<') {
      myDFPlayer.previous();
      Serial.println("Previous:");
      Serial.print("Current track:");
      Serial.println(myDFPlayer.readCurrentFileNumber() - 1);
      menu_options();
    }

    if (command == '>') {
      myDFPlayer.next();
      Serial.println("Next:");
      Serial.print("Current track:");
      Serial.println(myDFPlayer.readCurrentFileNumber() + 1);
      menu_options();
    }
  }
}

void menu_options() {
  Serial.println();
  Serial.println(F("=================================================================================================================================="));
  Serial.println(F("Commands:"));
  Serial.println(F(" [1-9] To select the MP3 file"));
  Serial.println(F(" [fXsY] Play song from folder X, song Y"));
  Serial.println(F(" [s] stopping reproduction"));
  Serial.println(F(" [p] pause/continue music"));
  Serial.println(F(" [r] toggle repeat mode"));
  Serial.println(F(" [vX] set volume to X"));
  Serial.println(F(" [+ or -] increases or decreases the volume"));
  Serial.println(F(" [< or >] forwards or backwards the track"));
  Serial.println();
  Serial.println(F("================================================================================================================================="));
}