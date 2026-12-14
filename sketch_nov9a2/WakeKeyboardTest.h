#pragma once
#include <BLEDevice.h>
#include <BLEHIDDevice.h>
#include <BLESecurity.h>
#include <esp_mac.h>

// 联调版只从 USB 接收固定测试命令，用于独立验证 Windows 蓝牙键盘唤醒。
namespace WakeKeyboard {
static BLECharacteristic *input = nullptr;
static BLECharacteristic *bootInput = nullptr;
static BLECharacteristic *protocol = nullptr;
static std::atomic<bool> connected(false);
static std::atomic<bool> advertiseAgain(false);
static bool armed = false;
static bool keyDown = false;
static uint32_t due = 0;
static uint32_t releasedAt = 0;
static char command[16];
static size_t length = 0;
static bool overflow = false;

class Callbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *) override { connected.store(true); }
  void onDisconnect(BLEServer *) override {
    connected.store(false);
    advertiseAgain.store(true);
  }
};

static void begin() {
  BLEDevice::init("ESP32 Wake Keyboard");
  BLESecurity::setCapability(ESP_IO_CAP_NONE);
  BLESecurity::setAuthenticationMode(true, false, true);
  BLESecurity::setInitEncryptionKey();
  BLESecurity::setRespEncryptionKey();
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new Callbacks());
  auto *hid = new BLEHIDDevice(server);
  static uint8_t reportMap[] = {
    0x05,0x01, 0x09,0x06, 0xA1,0x01, 0x85,0x01,
    0x05,0x07, 0x19,0xE0, 0x29,0xE7, 0x15,0x00, 0x25,0x01,
    0x75,0x01, 0x95,0x08, 0x81,0x02,
    0x75,0x08, 0x95,0x01, 0x81,0x01,
    0x19,0x00, 0x29,0x65, 0x15,0x00, 0x25,0x65,
    0x75,0x08, 0x95,0x06, 0x81,0x00, 0xC0
  };
  hid->manufacturer()->setValue(String("ESP32"));
  hid->pnp(2, 0x303A, 1, 0x0100);
  hid->hidInfo(0, 0x03);
  hid->reportMap(reportMap, sizeof(reportMap));
  input = hid->inputReport(1);
  bootInput = hid->bootInput();
  protocol = hid->protocolMode();
  hid->startServices();
  hid->setBatteryLevel(100);
  BLEAdvertising *advertising = BLEDevice::getAdvertising();
  esp_bd_addr_t address;
  if(esp_read_mac(address, ESP_MAC_BT) != ESP_OK) {
    Serial.println("WAKE BLE ADDRESS UNAVAILABLE");
    return;
  }
  // 键盘以独立且跨重启稳定的静态随机身份配对；经典蓝牙串口保持原地址。
  address[0] |= 0xC0;
  if(!advertising->setDeviceAddress(address)) {
    Serial.println("WAKE BLE ADDRESS FAILED");
    return;
  }
  advertising->setAppearance(HID_KEYBOARD);
  advertising->addServiceUUID(hid->hidService()->getUUID());
  advertising->start();
  Serial.println("WAKE TEST READY: WAKE, WAKE20, WAKECANCEL");
}

static void sendSpace(bool pressed) {
  uint8_t report[8] = {};
  if(pressed) report[2] = 0x2C;
  BLECharacteristic *target = protocol->getLength() == 1 && protocol->getData()[0] == 0 ? bootInput : input;
  target->setValue(report, sizeof(report));
  target->notify();
}

static void poll(uint32_t now) {
  if(!input) return;
  if(advertiseAgain.exchange(false)) BLEDevice::getAdvertising()->start();
  for(int i=0; i<32 && Serial.available(); ++i) {
    char c = static_cast<char>(Serial.read());
    if(c == '\n') {
      command[length] = '\0';
      if(!overflow && strcmp(command, "WAKECANCEL") == 0) armed = false;
      else if(!overflow && (strcmp(command, "WAKE") == 0 || strcmp(command, "WAKE20") == 0)) {
        due = now + (strcmp(command, "WAKE20") == 0 ? 20000 : 0);
        armed = true;
        Serial.println("WAKE ARMED");
      }
      length = 0;
      overflow = false;
    } else if(c != '\r') {
      if(c == '\0' || length >= sizeof(command)-1) overflow = true;
      else if(!overflow) command[length++] = c;
    }
  }
  if(keyDown && int32_t(now - releasedAt) >= 0) {
    if(connected.load()) sendSpace(false);
    keyDown = false;
    Serial.println("WAKE SPACE SENT");
  }
  if(armed && !keyDown && int32_t(now - due) >= 0) {
    if(connected.load()) {
      sendSpace(true);
      releasedAt = now + 45;
      keyDown = true;
      armed = false;
    } else if(uint32_t(now - due) >= 5000) {
      armed = false;
      Serial.println("WAKE FAILED: no BLE keyboard connection");
    }
  }
}
}
