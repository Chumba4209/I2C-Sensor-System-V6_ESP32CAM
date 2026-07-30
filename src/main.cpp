/*
 * Slave 5 — ESP32-CAM (AI-Thinker)
 * ---
 * Role: I2C SLAVE idles until the RPi master writes a trigger byte
 * (fired when CO2 crosses the threshold). On trigger, it powers up the
 * camera, captures one JPEG frame, and writes it to the onboard SD card
 * with a timestamped filename. No image data travels over I2C — only
 * the 1-byte trigger command and a 1-byte status reply.
 */

#include <Wire.h>
#include "esp_camera.h"
#include "SD_MMC.h"
#include "time.h"

#define SLAVE5_ADDR       0x0C     
#define CMD_CAPTURE        0x01

#define I2C_SDA_PIN         14
#define I2C_SCL_PIN         15

// AI-Thinker ESP32-CAM camera pin map
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

enum CaptureStatus : uint8_t {
  STATUS_IDLE = 0x00,
  STATUS_IN_PROGRESS = 0x01,
  STATUS_SUCCESS = 0x02,
  STATUS_FAIL = 0xFF
};

volatile bool captureRequested = false;
volatile uint8_t currentStatus = STATUS_IDLE;
bool cameraReady = false;
bool sdReady = false;

void onI2CReceive(int numBytes) {
  while (Wire.available()) {
    uint8_t cmd = Wire.read();
    if (cmd == CMD_CAPTURE && currentStatus != STATUS_IN_PROGRESS) {
      captureRequested = true;
    }
  }
}

void onI2CRequest() {
  Wire.write(currentStatus);
}

bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  if (psramFound()) {
    config.frame_size = FRAMESIZE_SVGA;   // 800x600, good balance for SD storage
    config.jpeg_quality = 12;
    config.fb_count = 2;
  } else {
    config.frame_size = FRAMESIZE_VGA;
    config.jpeg_quality = 15;
    config.fb_count = 1;
  }

  esp_err_t err = esp_camera_init(&config);
  return err == ESP_OK;
}

bool captureToSD() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("[Slave5] Capture failed: no frame buffer");
    return false;
  }

  char filename[48];
  snprintf(filename, sizeof(filename), "/co2_spike_%lu.jpg", millis());

  File file = SD_MMC.open(filename, FILE_WRITE);
  bool ok = false;
  if (file) {
    file.write(fb->buf, fb->len);
    file.close();
    ok = true;
    Serial.printf("[Slave5] Saved %s (%u bytes)\n", filename, fb->len);
  } else {
    Serial.println("[Slave5] Failed to open file on SD card");
  }

  esp_camera_fb_return(fb);
  return ok;
}

void setup() {
  Serial.begin(115200);

  // I2C slave interface to RPi
  Wire.begin((uint8_t)SLAVE5_ADDR, I2C_SDA_PIN, I2C_SCL_PIN, 100000);
  Wire.onReceive(onI2CReceive);
  Wire.onRequest(onI2CRequest);

  cameraReady = initCamera();
  if (!cameraReady) {
    Serial.println("[Slave5] WARNING: camera init failed");
  }

  // 1-bit mode frees GPIO14, which we're using for I2C SDA
  sdReady = SD_MMC.begin("/sdcard", true);
  if (!sdReady) {
    Serial.println("[Slave5] WARNING: SD card init failed");
  }

  Serial.printf("[Slave5] ESP32-CAM node ready at I2C address 0x%02X\n", SLAVE5_ADDR);
}

void loop() {
  if (captureRequested) {
    captureRequested = false;
    currentStatus = STATUS_IN_PROGRESS;

    bool ok = cameraReady && sdReady && captureToSD();
    currentStatus = ok ? STATUS_SUCCESS : STATUS_FAIL;
  }
  delay(10);
}
