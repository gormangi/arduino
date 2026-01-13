 #include <PxMatrix.h> 
 #include <Adafruit_GFX.h>

#define MATRIX_WIDTH 64 
#define MATRIX_HEIGHT 32

// HUB75 제어 핀(실제 배선 반영) 
#define PIN_LATCH 4 // LAT = 4 
#define PIN_OE 15 // OE = 15 
#define PIN_A 23 // A = 23 
#define PIN_B 22 // B = 22 (이전 공유값) 
#define PIN_C 5 // C = 5 
#define PIN_D 17 // D = 17 // 64x32는 보통 E 미사용

// PxMatrix 1.8.1 생성자: LATCH, OE, A, B, C, D 
PxMATRIX display(MATRIX_WIDTH, MATRIX_HEIGHT, PIN_LATCH, PIN_OE, PIN_A, PIN_B, PIN_C, PIN_D);

unsigned long lastRefresh = 0;

void setup() { 
  Serial.begin(115200); 
  delay(200);

  // 64x32 P5는 보통 1/16 스캔 
  display.begin(16);

  display.setBrightness(120); 
  display.setTextWrap(false); 
  display.setTextSize(1);

  display.clearDisplay(); 
  display.setTextColor(display.color565(255, 255, 255)); 
  display.setCursor(2, 12); 
  display.print("HUB75 Ready");

  display.setTextColor(display.color565(0, 255, 0)); 
  display.setCursor(2, 24); 
  display.print("LAT=4 OE=15 A=23 B=22 C=5 D=17"); 
}

void loop() { 
  // 약 2ms마다 refresh 
  unsigned long now = millis(); 
  if (now - lastRefresh >= 2) { 
    lastRefresh = now; display.display(70); // 50~90 사이에서 환경에 맞게 조정 
  } 
}