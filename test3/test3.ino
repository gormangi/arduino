#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <Fonts/Font4x5Fixed.h>
#include <WiFi.h>
#include <WiFiManager.h> // https://github.com/tzapu/WiFiManager

#define PANEL_RES_X 64
#define PANEL_RES_Y 32
#define PANEL_CHAIN 1

MatrixPanel_I2S_DMA* dma_display = nullptr;

// ---- 유틸: 문자열을 패널폭에 맞게 잘라내기 ----
String fitToPanel(const String& s) {
  int16_t x1, y1;
  uint16_t w, h;

  String result;
  for (int i = 0; i < s.length(); i++) {
    String temp = result + s[i];
    dma_display->getTextBounds(temp, 0, 0, &x1, &y1, &w, &h);
    if (w > PANEL_RES_X) break;   // 초과하면 중단
    result = temp;
  }
  return result;
}

// ---- 디스플레이 헬퍼 ----
void drawCentered(const String& s, uint16_t color, uint8_t y, uint8_t textSize = 1) {
  int16_t x1, y1; uint16_t w, h;
  dma_display->setTextSize(textSize);
  dma_display->setFont(&Font4x5Fixed);
  dma_display->getTextBounds(s, 0, 0, &x1, &y1, &w, &h);
  int16_t x = (PANEL_RES_X - w) / 2;
  if (x < 0) x = 0;
  dma_display->setCursor(x, y);
  dma_display->setTextColor(color);
  dma_display->print(fitToPanel(s));
}

void showStatus(const String& line1, const String& line2 = "") {
  dma_display->clearScreen();
  uint16_t white = dma_display->color444(15,15,15);
  drawCentered(line1, white, 12, 1);
  if (line2.length()) drawCentered(line2, white, 24, 1);
}

// ---- WiFi 포털 실행 ----
bool startWiFiPortal(uint32_t portalTimeoutSec = 180) {
  WiFi.mode(WIFI_STA); // 기본은 스테이션 모드
  WiFiManager wm;

  // 포털 타임아웃 설정
  wm.setConfigPortalTimeout(portalTimeoutSec);

  // SSID/비번 구성
  String chip = String((uint32_t)ESP.getEfuseMac(), HEX);
  chip.toUpperCase();
  String apSsid = "TICKER-WIFI-SETUP";

  // 상태 표시: 연결 시도
  showStatus("Please connect WiFi", "AP : TICKER-WIFI-SETUP");
  // 저장된 자격증명으로 자동 연결 시도
  bool res = wm.autoConnect(apSsid.c_str());

  if (!res) {
    // 자동 연결 실패 → 포털 열렸으나 시간 내 설정 실패 혹은 취소
    showStatus("AP설정 실패", "재시도 또는 재부팅");
    return false;
  } else {
    // 연결 성공
    IPAddress ip = WiFi.localIP();
    dma_display->clearScreen();
    drawCentered("WiFi 연결됨", dma_display->color444(0,15,0), 10, 1);
    drawCentered(ip.toString().c_str(), dma_display->color444(0,15,0), 22, 1);
    delay(1200);
    return true;
  }
}

void setup() {
  Serial.begin(115200);

  // 패널 초기화
  HUB75_I2S_CFG mxconfig(PANEL_RES_X, PANEL_RES_Y, PANEL_CHAIN);
  dma_display = new MatrixPanel_I2S_DMA(mxconfig);
  dma_display->begin();
  dma_display->setBrightness8(100);
  dma_display->setFont(&Font4x5Fixed);
  dma_display->setTextWrap(false);
  dma_display->clearScreen();

  // WiFi 포털 시퀀스
  // 1) 저장된 AP로 자동 연결을 시도하고, 실패 시 AP 모드 포털을 띄움
  // 2) 포털 타임아웃(예: 180초) 내 설정/연결에 성공하면 true
  // 3) 실패 시 몇 번 재시도 후 포기하거나, 사용자가 리셋하도록 안내
  const int maxAttempts = 2;
  int attempt = 0;
  bool connected = false;

  while (attempt < maxAttempts && !connected) {
    attempt++;
    bool ok = startWiFiPortal(180);
    if (ok && WiFi.status() == WL_CONNECTED) {
      connected = true;
      break;
    }
    // 재시도 대기 표시
    showStatus("재시도 대기...", String("시도 ") + attempt + "/" + maxAttempts);
    delay(1500);
  }

  if (!connected) {
    // 장시간 실패 시에도 디스플레이는 계속 동작
    showStatus("WiFi 미연결", "AP 재부팅 필요");
    // 필요 시 여기서 deep sleep, 소프트리셋 등 선택
    // ESP.restart();
  }
}

void loop() {
  // 연결 상태에 따라 다른 정보 표시 가능
  if (WiFi.status() == WL_CONNECTED) {
    // 예시: 기존 렌더링
    dma_display->setCursor(1, 29);
    dma_display->setTextSize(2);
    dma_display->setTextColor(dma_display->color444(0,15,0));
    dma_display->print(fitToPanel("0.08873"));
  } else {
    // 연결 안된 경우 간단한 힌트 표시(깜빡임)
    static uint32_t t0 = millis();
    static bool on = false;
    if (millis() - t0 > 700) {
      t0 = millis();
      on = !on;
      dma_display->clearScreen();
      if (on) {
        drawCentered("WiFi OFFLINE", dma_display->color444(15,0,0), 16, 1);
      }
    }
  }

  delay(2000);
}