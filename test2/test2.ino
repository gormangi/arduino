#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <Fonts/Org_01.h>
#include <Fonts/Font4x5Fixed.h>
#include <Fonts/Font5x7Fixed.h>
#include <WiFiManager.h>
#include <WiFi.h> // WiFi.status()를 사용하기 위해 추가

#define PANEL_RES_X 64
#define PANEL_RES_Y 32
#define PANEL_CHAIN 1

MatrixPanel_I2S_DMA* dma_display = nullptr;
WiFiManager wifiManager;

/**
* 패널 길이에 맞게 문자열 자르기
*/
String fitToPanel(const String& s) {
  int16_t x1, y1;   // dummy
  uint16_t w, h;    // 실제로는 w만 쓸 것임

  String result;
  for (int i = 0; i < s.length(); i++) {
    String temp = result + s[i];
    dma_display->getTextBounds(temp, 0, 0, &x1, &y1, &w, &h);

    if (w > PANEL_RES_X) break;  // 폭이 패널 넘어가면 중단
    result = temp;
  }
  return result;
}

/**
* 공장초기화
*/
void factoryResetAll() {
  // 1) 칩에 저장된 STA 크리덴셜 삭제 + Wi-Fi OFF
  WiFi.disconnect(true, true);

  // 2) WiFiManager 저장값 초기화
  WiFiManager wm;
  wm.resetSettings();

  delay(500);
  ESP.restart();
}

/**
* 버튼 길게 누름 감지
*/
const int BTN_PIN = 0;                    // BOOT 버튼
const unsigned long LONG_PRESS_MS = 3000; // 3초 이상이면 공장초기화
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
      factoryResetAll();
      return true; // 재부팅으로 사실상 반환 안 됨
    }
  }
  prevPressed = pressed;
  return false;
}

/**
* 테두리 표시
*/
void drawRectPenal() {
  uint16_t borderColor = dma_display->color565(250, 210, 229);
  dma_display->drawRect(0, 0, PANEL_RES_X, PANEL_RES_Y, borderColor);
}

/**
* SYMBOL표시
*/
void printSymbol(char* symbol) {
  dma_display->setCursor(2, 7);
  dma_display->setFont(&Org_01);
  dma_display->setTextWrap(false);
  dma_display->setTextSize(1);
  dma_display->setTextColor(dma_display->color565(3, 251, 255));
  dma_display->print(fitToPanel(symbol));
}

/**
* 가격표시
*/
void printPrice(char* price){
  dma_display->setCursor(2, 19);
  dma_display->setFont(&Font4x5Fixed);
  dma_display->setTextWrap(false);
  dma_display->setTextSize(2);
  dma_display->setTextColor(dma_display->color444(0,15,0));
  dma_display->print(fitToPanel(price));
}

/**
* 24시간 내 변동률 표시
*/
void print24Vol(char* vol){  
  dma_display->setCursor(24, 30);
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

// =================================================================
// setup()과 loop() 함수
// =================================================================

void setup() {
  Serial.begin(115200);

  pinMode(BTN_PIN, INPUT_PULLUP); // boot 버튼

  // 1. 디스플레이를 먼저 초기화합니다.
  HUB75_I2S_CFG mxconfig(PANEL_RES_X, PANEL_RES_Y, PANEL_CHAIN);
  dma_display = new MatrixPanel_I2S_DMA(mxconfig);
  dma_display->begin();
  dma_display->setBrightness8(100);
  dma_display->clearScreen();
  
  // 2. 패널에 WiFi 설정 모드 진입 메시지를 표시합니다.
  dma_display->setFont(&Font5x7Fixed);

  dma_display->setCursor(8, 10);
  dma_display->setTextSize(1);
  dma_display->setTextColor(dma_display->color565(250, 250, 250));
  dma_display->print("WiFi SETUP");

  dma_display->setCursor(21, 20);
  dma_display->setTextSize(1);
  dma_display->setTextColor(dma_display->color565(250, 250, 250));
  dma_display->print("AP :");

  dma_display->setCursor(2, 30);
  dma_display->setTextSize(1);
  dma_display->setTextColor(dma_display->color565(0, 255, 255));
  dma_display->print("Ticker-Setup");
  
  // 3. WiFiManager를 실행합니다.
  // autoConnect는 blocking 함수이므로, 연결되거나 타임아웃 될 때까지 여기서 대기합니다.
  wifiManager.autoConnect("Ticker-Setup");

  // 4. WiFi 연결 상태를 확인하고 그에 따라 다른 화면을 표시합니다.
  dma_display->clearScreen(); // 이전 메시지 지우기

  if (WiFi.status() == WL_CONNECTED) {
    // ✅ 연결 성공
    dma_display->setCursor(5, 20);
    dma_display->setTextColor(dma_display->color565(0, 255, 0));
    dma_display->print("Connected!");
    delay(4000); // 2초간 성공 메시지 표시
  } else {
    // ❌ 연결 실패 (타임아웃 등)
    Serial.println("Failed to connect. Restarting...");
    
    dma_display->setCursor(15, 10);
    dma_display->setTextColor(dma_display->color565(255, 0, 0));
    dma_display->print("Failed!");
    
    dma_display->setCursor(5, 20);
    dma_display->print("Restarting..");
    delay(3000);
    ESP.restart(); // 3초 후 재부팅하여 다시 시도
  }
}

void loop() {  
  dma_display->clearScreen();
  checkLongPressToFactoryReset(); // boot 버튼 길게누름 감지 (공장초기화)
  drawRectPenal();
  printSymbol("BTCUSDT");
  printPrice("0.0887334"); // 가격표시
  print24Vol("-30.97%");
  delay(5000); // 실제 운영 시에는 데이터 갱신 주기에 맞게 조절
}