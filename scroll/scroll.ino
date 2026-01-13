#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <Fonts/Org_01.h>
#include <Fonts/Font4x5Fixed.h>
#include <Fonts/Font5x7Fixed.h>
#include <WiFiManager.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <vector>

#define PANEL_RES_X 64
#define PANEL_RES_Y 32
#define PANEL_CHAIN 1

MatrixPanel_I2S_DMA* dma_display = nullptr;
WiFiManager wifiManager;

struct CoinInfo {
  String symbol;
  String price;
  String change;
};

std::vector<CoinInfo> coins;
int currentIndex = 0;
unsigned long lastSwitchTime = 0;
unsigned long lastUpdateTime = 0;
unsigned long lastListUpdate = 0;

// --- 스크롤 애니메이션을 위한 새 변수들 ---
bool isScrolling = false;             // 현재 스크롤 중인지 여부를 나타내는 플래그
unsigned long scrollStartTime = 0;    // 스크롤 시작 시간
const int SCROLL_DURATION_MS = 800;   // 스크롤 애니메이션 지속 시간 (밀리초)
const int FRAME_INTERVAL_MS  = 33;     // 프레임 간격 (≈30fps)
unsigned long lastFrameTime = 0;

String updateTicker = "0";

/**
 * API 호출 → 코인 리스트 갱신
 */
void updateCoinList() {
  HTTPClient http;
  http.begin("http://134.185.101.248:14010/api/coinInfo");
  int code = http.GET();

  if (code == 200) {
    String payload = http.getString();
    StaticJsonDocument<8192> doc;
    DeserializationError err = deserializeJson(doc, payload);

    if (!err) {
      JsonArray arr = doc["coinList"].as<JsonArray>();
      coins.clear();

      for (JsonObject obj : arr) {
        CoinInfo c;
        c.symbol = (const char*)obj["symbol"];
        c.price  = (const char*)obj["price"];
        c.change = (const char*)obj["priceChangePercent"];
        coins.push_back(c);
      }
      Serial.printf("✅ 코인리스트 업데이트 (총 %d개)\n", coins.size());
    } else {
      Serial.println("❌ JSON 파싱 에러");
    }
  } else {
    Serial.printf("❌ HTTP 에러: %d\n", code);
  }
  http.end();
}

/*
* updateTicker
*/
void tickerUpdate() {
  HTTPClient http;
  http.begin("http://134.185.101.248:14010/updateTicker?updateTickerVal=0");
  int code = http.GET();
  if (code == 200) {
    http.end();
  } else {
    http.end();
  }
}

/**
 * 패널 길이에 맞게 문자열 자르기
 */
String fitToPanel(const String& s) {
  int16_t x1, y1;
  uint16_t w, h;

  String result;
  for (int i = 0; i < s.length(); i++) {
    String temp = result + s[i];
    dma_display->getTextBounds(temp.c_str(), 0, 0, &x1, &y1, &w, &h);
    if (w > PANEL_RES_X) break;
    result = temp;
  }
  return result;
}

/**
 * 공장초기화
 */
void factoryResetAll() {
  WiFi.disconnect(true, true);
  WiFiManager wm;
  wm.resetSettings();
  delay(500);
  ESP.restart();
}

/**
 * 버튼 길게 누름 감지
 */
const int BTN_PIN = 0;
const unsigned long LONG_PRESS_MS = 3000;
bool checkLongPressToFactoryReset() {
  static bool prevPressed = false;
  static unsigned long pressedAt = 0;

  bool pressed = (digitalRead(BTN_PIN) == LOW);
  if (pressed && !prevPressed) {
    pressedAt = millis();
  } else if (!pressed && prevPressed) {
    pressedAt = 0;
  }

  if (pressed && pressedAt && (millis() - pressedAt >= LONG_PRESS_MS)) {
    delay(200);
    if (digitalRead(BTN_PIN) == LOW) {
      factoryResetAll();
      return true;
    }
  }
  prevPressed = pressed;
  return false;
}

/**
 * 가격표시 (스크롤을 위해 x_offset 파라미터 추가)
 */
void printPrice(char* symbol, char* price, char* vol, int x_offset) {
  // 심볼 표시
  dma_display->setCursor(1 + x_offset, 7);
  dma_display->setFont(&Org_01);
  dma_display->setTextWrap(false);
  dma_display->setTextSize(1);
  dma_display->setTextColor(dma_display->color565(3, 251, 255));
  dma_display->print(fitToPanel(symbol));

  // 가격 표시
  dma_display->setCursor(1 + x_offset, 19);
  dma_display->setFont(&Font4x5Fixed);
  dma_display->setTextWrap(false);
  dma_display->setTextSize(2);
  dma_display->setTextColor(dma_display->color444(0, 15, 0));
  dma_display->print(fitToPanel(price));

  // 24시간 변동률 표시
  dma_display->setCursor(24 + x_offset, 30);
  dma_display->setFont(&Font5x7Fixed);
  dma_display->setTextWrap(false);
  dma_display->setTextSize(1);
  if (vol[0] == '+') {
    dma_display->setTextColor(dma_display->color565(24, 0, 245));
  } else {
    dma_display->setTextColor(dma_display->color565(255, 0, 0));
  }
  dma_display->print(vol);
}


/**
 * 부드러운 스크롤 애니메이션
 */
void drawScrolling() {
    unsigned long now = millis();

    // 프레임 간격 제어 (30fps)
    if (now - lastFrameTime < FRAME_INTERVAL_MS) {
        return; 
    }
    lastFrameTime = now;

    unsigned long elapsed = now - scrollStartTime;

    // 애니메이션 종료 처리
    if (elapsed > SCROLL_DURATION_MS) {
        isScrolling = false;
        currentIndex = (currentIndex + 1) % coins.size();
        Serial.printf(">>> %s (으)로 전환 완료\n", coins[currentIndex].symbol.c_str());

        dma_display->fillScreen(0);
        printPrice(
            (char*)coins[currentIndex].symbol.c_str(),
            (char*)coins[currentIndex].price.c_str(),
            (char*)coins[currentIndex].change.c_str(),
            0
        );
        dma_display->flipDMABuffer();
        return;
    }

    // 진행률 (0.0 ~ 1.0)
    float progress = (float)elapsed / SCROLL_DURATION_MS;
    int scrollOffset = (int)(progress * PANEL_RES_X);

    // 🔥 깜빡임 방지: 배경 초기화 후 그리기
    dma_display->fillScreen(0);

    // 현재 코인 (왼쪽으로 이동)
    CoinInfo& currentCoin = coins[currentIndex];
    printPrice(
        (char*)currentCoin.symbol.c_str(),
        (char*)currentCoin.price.c_str(),
        (char*)currentCoin.change.c_str(),
        -scrollOffset
    );

    // 다음 코인 (오른쪽에서 진입)
    int nextIndex = (currentIndex + 1) % coins.size();
    CoinInfo& nextCoin = coins[nextIndex];
    printPrice(
        (char*)nextCoin.symbol.c_str(),
        (char*)nextCoin.price.c_str(),
        (char*)nextCoin.change.c_str(),
        PANEL_RES_X - scrollOffset
    );

    // 🔥 더블 버퍼링 적용 → 부드럽게 표시
    dma_display->flipDMABuffer();
}


// =================================================================
// setup()과 loop() 함수
// =================================================================

void setup() {
  Serial.begin(115200);
  pinMode(BTN_PIN, INPUT_PULLUP);

  HUB75_I2S_CFG mxconfig(PANEL_RES_X, PANEL_RES_Y, PANEL_CHAIN);
  dma_display = new MatrixPanel_I2S_DMA(mxconfig);
  dma_display->begin();
  dma_display->setBrightness8(60);
  dma_display->clearScreen();
  
  dma_display->setFont(&Font5x7Fixed);
  dma_display->setCursor(8, 10);
  dma_display->setTextSize(1);
  dma_display->setTextColor(dma_display->color565(250, 250, 250));
  dma_display->print("WiFi SETUP");
  dma_display->setCursor(21, 20);
  dma_display->print("AP :");
  dma_display->setCursor(2, 30);
  dma_display->setTextColor(dma_display->color565(0, 255, 255));
  dma_display->print("Ticker-Setup");
  
  wifiManager.autoConnect("Ticker-Setup");

  dma_display->clearScreen();
  if (WiFi.status() == WL_CONNECTED) {
    dma_display->setCursor(5, 20);
    dma_display->setTextColor(dma_display->color565(0, 255, 0));
    dma_display->print("Connected!");
    delay(2000);
    
    // ✅ 최초 1회 코인리스트 불러오기 추가
    updateCoinList();
    if (!coins.empty()) {
      dma_display->clearScreen();
      printPrice(
        (char*)coins[0].symbol.c_str(),
        (char*)coins[0].price.c_str(),
        (char*)coins[0].change.c_str(),
        0
      );
    }
  } else {
    Serial.println("Failed to connect. Restarting...");
    dma_display->setCursor(15, 10);
    dma_display->setTextColor(dma_display->color565(255, 0, 0));
    dma_display->print("Failed!");
    dma_display->setCursor(5, 20);
    dma_display->print("Restarting..");
    delay(3000);
    ESP.restart();
  }
}

void loop() {
  checkLongPressToFactoryReset();
  unsigned long now = millis();

  // 만약 스크롤 애니메이션이 진행 중이라면, 애니메이션만 그림
  if (isScrolling) {
      drawScrolling();
      return; // 애니메이션 중에는 아래 로직을 건너뜀
  }

  // 1) 코인 설정이 변경되면 전체 리스트 다시 조회
  if (updateTicker.toInt() > 0) {
    delay(1500);
    updateCoinList();
    tickerUpdate();
    lastListUpdate = now;
    currentIndex = 0;
  }

  if (coins.empty()) {
    delay(1000);
    return;
  }

  // 2) 20초마다 다음 코인으로의 "전환 시작"
  if (now - lastSwitchTime >= 20000) {
    isScrolling = true;         // 스크롤 시작 플래그 ON
    scrollStartTime = now;      // 스크롤 시작 시간 기록
    lastSwitchTime = now;
  }

  // 3) 1초마다 현재 심볼 가격 갱신 (애니메이션 중이 아닐 때만)
  if (now - lastUpdateTime >= 1000) {
    lastUpdateTime = now;

    HTTPClient http;
    http.begin("http://134.185.101.248:14010/api/coinInfo");
    int code = http.GET();

    if (code == 200) {
      String payload = http.getString();
      StaticJsonDocument<8192> doc;
      if (!deserializeJson(doc, payload)) {
        updateTicker = doc["updateTicker"].as<String>();  // 코인설정 변경여부 1: 변경됨 , 0: 변경없음
        JsonArray arr = doc["coinList"].as<JsonArray>();
        for (JsonObject obj : arr) {
          const char* symbol = obj["symbol"];
          if (strcmp(symbol, coins[currentIndex].symbol.c_str()) == 0) {
            // 현재 코인 정보 업데이트
            coins[currentIndex].price  = (const char*)obj["price"];
            coins[currentIndex].change = (const char*)obj["priceChangePercent"];
            
            // 현재 코인 정보 다시 그리기 (위치 이동 없음)
            dma_display->clearScreen();
            printPrice(
              (char*)coins[currentIndex].symbol.c_str(),
              (char*)coins[currentIndex].price.c_str(),
              (char*)coins[currentIndex].change.c_str(),
              0 // 오프셋 없음
            );
            break;
          }
        }
      }
    }
    http.end();
  }
}