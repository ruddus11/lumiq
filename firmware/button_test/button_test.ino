// 루미Q 버튼 배선 확인용 (ESP32-C3 SuperMini)
// 보드: ESP32C3 Dev Module, USB CDC On Boot: Enabled, 시리얼 115200
#define BTN_PIN 3
#define LED_PIN 6

void setup() {
  Serial.begin(115200);
  pinMode(BTN_PIN, INPUT);   // 외부 풀업 R3 사용 (안 달았으면 INPUT_PULLUP)
  pinMode(LED_PIN, OUTPUT);
}

void loop() {
  bool pressed = digitalRead(BTN_PIN) == LOW;
  digitalWrite(LED_PIN, pressed ? HIGH : LOW);
  static bool last = false;
  if (pressed != last) {
    Serial.println(pressed ? "눌림" : "뗌");
    last = pressed;
  }
  delay(10);
}
