#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>

#define PANEL_RES_X 64      // Number of pixels wide of each INDIVIDUAL panel module. 
#define PANEL_RES_Y 32     // Number of pixels tall of each INDIVIDUAL panel module.
#define PANEL_CHAIN 1      // Total number of panels chained one to another

//MatrixPanel_I2S_DMA dma_display;
MatrixPanel_I2S_DMA *dma_display = nullptr;

const int BTN_PIN = 0;              // BOOT 버튼
const unsigned long LONG_PRESS_MS = 3000; // 3초 이상이면 공장초기화
const char* PORTAL_SSID = "Indicator-WiFi-SETUP";
const int CONNECT_TIMEOUT_SEC = 20;
const int PORTAL_TIMEOUT_SEC  = 600;

const char* DEFAULT_API_URL = "http://134.185.101.248:14010/api/btcusdt";

// 커스텀 설정 저장용
Preferences prefs;

// ===== 표시부(필요 시 RGB 매트릭스 연동) =====
void showStatus(const char* msg) {
  Serial.println(msg);
  if (dma_display) {
    dma_display->clearScreen();
    dma_display->setTextSize(1);
    dma_display->setTextColor(dma_display->color565(0, 150, 255)); // 하늘색
    dma_display->setCursor(2, 12);
    dma_display->print(msg);
  }
}

// ===== 공장초기화 =====
void factoryResetAll() {
  showStatus("Factory Reset: clearing WiFi & configs...");

  // 1) 칩에 저장된 STA 크리덴셜 삭제 + Wi-Fi OFF
  WiFi.disconnect(true, true);

  // 2) WiFiManager 저장값 초기화
  WiFiManager wm;
  wm.resetSettings();

  // 3) 커스텀 설정(Preferences) 초기화
  prefs.begin("cfg", false);
  prefs.clear();
  prefs.end();

  // 필요 시 파일시스템 사용 중이면 포맷 또는 파일 삭제
  // LittleFS.format();  // 사용 중일 때만

  delay(500);
  ESP.restart();
}

// ===== 버튼 길게 누름 감지 =====
bool checkLongPressToFactoryReset() {
  static bool prevPressed = false;
  static unsigned long pressedAt = 0;

  bool pressed = (digitalRead(BTN_PIN) == LOW); // 풀업 가정
  if (pressed && !prevPressed) {
    pressedAt = millis();
  } else if (!pressed && prevPressed) {
    pressedAt = 0;
  }

  // 길게 누름 판정
  if (pressed && pressedAt && (millis() - pressedAt >= LONG_PRESS_MS)) {
    // 재확인(노이즈 방지용 짧은 대기)
    delay(200);
    if (digitalRead(BTN_PIN) == LOW) {
      showStatus("Long press detected → Factory Reset");
      factoryResetAll();
      return true; // 재부팅으로 사실상 반환 안 됨
    }
  }

  prevPressed = pressed;
  return false;
}

// ===== 네트워크 연결(자동 + 실패 시 포털) =====
WiFiManager wm;

bool tryAutoConnect() {
  wm.setConnectTimeout(CONNECT_TIMEOUT_SEC);
  bool ok = wm.autoConnect(PORTAL_SSID);
  if (ok) {
    Serial.print("Wi-Fi 연결 성공, IP: ");
    Serial.println(WiFi.localIP());
    return true;
  } else {
    Serial.println("자동 연결 실패");
    return false;
  }
}

bool openConfigPortal() {
  wm.setConfigPortalTimeout(PORTAL_TIMEOUT_SEC);
  showStatus("Config Portal Open: connect to AP");
  bool ok = wm.startConfigPortal(PORTAL_SSID);
  if (ok) {
    showStatus("New Wi-Fi settings saved");
    return true;
  } else {
    showStatus("Portal timed out or cancelled");
    return false;
  }
}

void connectOrPortalWithRetries(int failThreshold = 5) {
  if (tryAutoConnect()) return;

  for (int i = 0; i < failThreshold; i++) {
    delay(1000);
    Serial.printf("재시도 %d/%d...\n", i + 1, failThreshold);
    if (tryAutoConnect()) return;

    // 재시도 중에도 길게 누름 감지(사용자 강제 초기화 허용)
    if (checkLongPressToFactoryReset()) return; // 재부팅됨
  }

  if (!openConfigPortal()) {
    // 포털에서도 저장 안 됨 → 대기 후 재부팅
    showStatus("No new settings → reboot in 10s");
    delay(10000);
    ESP.restart();
  }
}

// ===== 가격 조회/표시 =====
String apiUrl = DEFAULT_API_URL;

String fetchPrice() {
  if (WiFi.status() != WL_CONNECTED) return "";
  HTTPClient http;
  http.setTimeout(5000);
  http.begin(apiUrl);
  int code = http.GET();
  String priceStr;
  if (code == 200) {
    String payload = http.getString();
    StaticJsonDocument<512> doc;
    auto err = deserializeJson(doc, payload);
    if (!err) {
      const char* price = doc["price"];
      if (price) priceStr = price;
    } else {
      Serial.printf("JSON 오류: %s\n", err.c_str());
    }
  } else {
    Serial.printf("HTTP 오류: %d\n", code);
  }
  http.end();
  return priceStr;
}

void displayPriceOnMatrix(const String& price) {
  if (!dma_display) return; // 패널 객체가 없으면 종료

  // 1. 화면 지우기
  dma_display->clearScreen();

  // 2. 심볼 표시 (예: 노란색 작은 글씨)
  dma_display->setTextSize(1); // 1: 5x7 픽셀 폰트
  dma_display->setTextColor(dma_display->color565(255, 255, 0)); // 노란색
  dma_display->setCursor(3, 2);  // x, y 위치
  dma_display->print("BTC/USDT");

  // 3. 가격 표시 (예: 흰색 큰 글씨)
  dma_display->setTextSize(2); // 2: 10x14 픽셀 폰트
  dma_display->setTextColor(dma_display->color565(255, 255, 255)); // 흰색

  // 가격 길이에 따라 중앙 정렬 (간단한 계산)
  int16_t x1, y1;
  uint16_t w, h;
  String formattedPrice = "$" + price;
  dma_display->getTextBounds(formattedPrice, 0, 0, &x1, &y1, &w, &h);
  dma_display->setCursor((PANEL_RES_X - w) / 2, 15); // 중앙에 위치
  
  dma_display->print(formattedPrice);
}

// ===== 기본 루프 =====
unsigned long lastFetch = 0;
const unsigned long fetchInterval = 5000;

void setup() {
  Serial.begin(115200);
  delay(300);

  // ======== Matrix Panel Initialization ========
  HUB75_I2S_CFG mxconfig(
    PANEL_RES_X,   // module width
    PANEL_RES_Y,   // module height
    PANEL_CHAIN    // Chain length
  );

  mxconfig.gpio.e = 18;
  mxconfig.clkphase = false;
  mxconfig.driver = HUB75_I2S_CFG::FM6126A;

  // Display Setup
  dma_display = new MatrixPanel_I2S_DMA(mxconfig);
  dma_display->begin();
  dma_display->setBrightness8(90); //0-255
  dma_display->clearScreen();
  dma_display->setTextWrap(false); // 긴 텍스트 자동 줄바꿈 방지
  // ===========================================

  pinMode(BTN_PIN, INPUT_PULLUP);

  // 부팅 직후 일정 시간 동안 길게 누르면 바로 공장초기화 허용
  unsigned long bootWindow = millis();
  while (millis() - bootWindow < 1500) { // 1.5초 동안 체크
    if (checkLongPressToFactoryReset()) return; // 재부팅됨
    delay(10);
  }

  // 네트워크 연결(실패 5회 → 포털)
  connectOrPortalWithRetries(5);
}

void loop() {
  // 상시 길게 누름 감지: 운영 중에도 초기화 가능
  checkLongPressToFactoryReset();

  if (WiFi.status() == WL_CONNECTED) {
    unsigned long now = millis();
    if (now - lastFetch >= fetchInterval) {
      lastFetch = now;
      String price = fetchPrice();
      if (price.length()) displayPriceOnMatrix(price);
      else Serial.println("가격 조회 실패 ㅠㅠ");
    }
  } else {
    // 끊겼을 때 자동 복구(간단 재시도 → 포털)
    static unsigned long lastRetry = 0;
    if (millis() - lastRetry > 5000) {
      lastRetry = millis();
      connectOrPortalWithRetries(5);
    }
  }
}