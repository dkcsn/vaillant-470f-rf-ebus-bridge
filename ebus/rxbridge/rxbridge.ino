#include <WiFi.h>
#include "settings.h"

WiFiServer server(3333);
WiFiClient client;
HardwareSerial receiver(1);

void setup() {
  receiver.setRxBufferSize(2048);
  receiver.begin(2400, SERIAL_8N1, RX_GPIO, UNUSED_TX_GPIO);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  server.begin();
}

void loop() {
  if (!client.connected()) {
    client = server.accept();
    if (client) client.setNoDelay(true);
  }
  uint8_t bytes[128];
  size_t count = 0;
  while (count < sizeof(bytes) && receiver.available()) {
    bytes[count++] = receiver.read();
  }
  if (count && client.connected() && client.write(bytes, count) != count) client.stop();
  if (client.available()) client.stop();
  delay(1);
}
