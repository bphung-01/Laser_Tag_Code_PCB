// hello.ino
// Test sketch for the WiFi ESP click: prints "hello" once a second.
// If you see it in the Arduino Serial Monitor (115200 baud), flashing the
// ESP through the Nucleo works. See ESP_Programmer/README.md.

unsigned long count = 0;

void setup() {
  Serial.begin(115200);
}

void loop() {
  Serial.print("hello ");
  Serial.println(count++);
  delay(1000);
}
