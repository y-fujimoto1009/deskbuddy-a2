#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>

// Pin assignment matches the Pixel Monitor 1.54 A3 carrier.
constexpr int kClock = D2;
constexpr int kData = D10;
constexpr int kReset = D3;
constexpr int kCommand = D1;
constexpr int kSelect = D4;
constexpr uint32_t kSpiHz = 10000000;
constexpr uint8_t kRotation = 0;
constexpr bool kInvertDisplay = true;

constexpr int kScreenSize = 240;
constexpr int kFaceWidth = 192;
constexpr int kFaceHeight = 132;
constexpr uint16_t kBackground = 0x0864;
constexpr uint16_t kEye = 0x77F9;
constexpr uint16_t kCheek = 0xFB54;

Adafruit_ST7789 lcd(&SPI, kSelect, kCommand, kReset);
GFXcanvas16 face(kFaceWidth, kFaceHeight);

struct Pose {
  uint16_t durationMs;
  int8_t gaze;
  uint8_t eyeHeight;
  bool smile;
};

constexpr Pose kPoses[] = {
    {1900,  0, 54, false},
    {  55,  0, 26, false},
    {  90,  0,  6, false},
    {  55,  0, 26, false},
    {1250,  0, 54, false},
    {  45, -6, 52, false},
    { 950,-14, 50, false},
    {  45, -6, 52, false},
    {1700,  0, 54, false},
    {  45,  6, 52, false},
    { 950, 14, 50, false},
    {  45,  6, 52, false},
    {1200,  0, 36, true},
    {  80,  0,  6, true},
    {1450,  0, 54, false},
};

size_t poseIndex = 0;
uint32_t poseStarted = 0;

void drawFace(int gaze, int eyeHeight, bool smile) {
  face.fillScreen(kBackground);
  const int eyeTop = 49 - eyeHeight / 2;
  const int eyeRadius = min(12, eyeHeight / 2);
  face.fillRoundRect(39 + gaze, eyeTop, 34, eyeHeight, eyeRadius, kEye);
  face.fillRoundRect(119 + gaze, eyeTop, 34, eyeHeight, eyeRadius, kEye);

  if (smile) {
    face.fillRoundRect(24, 78, 19, 8, 4, kCheek);
    face.fillRoundRect(149, 78, 19, 8, 4, kCheek);
    face.fillCircle(96, 92, 14, kEye);
    face.fillRect(81, 77, 31, 15, kBackground);
  } else {
    face.fillRoundRect(88 + gaze / 2, 93, 16, 6, 3, kEye);
  }

  lcd.drawRGBBitmap((kScreenSize - kFaceWidth) / 2,
                    (kScreenSize - kFaceHeight) / 2,
                    face.getBuffer(), kFaceWidth, kFaceHeight);
}

void setup() {
  // Explicit pin mapping keeps the boot-strapping pins free.
  SPI.begin(kClock, -1, kData, kSelect);
  lcd.init(kScreenSize, kScreenSize, SPI_MODE0);
  lcd.setSPISpeed(kSpiHz);
  lcd.setRotation(kRotation);
  lcd.invertDisplay(kInvertDisplay);
  lcd.fillScreen(kBackground);
  if (face.getBuffer() == nullptr) {
    lcd.setCursor(12, 12);
    lcd.setTextColor(ST77XX_WHITE);
    lcd.print("Face buffer unavailable");
    return;
  }

  drawFace(kPoses[0].gaze, kPoses[0].eyeHeight, kPoses[0].smile);
  poseStarted = millis();
}

void loop() {
  if (face.getBuffer() == nullptr) {
    delay(100);
    return;
  }

  const uint32_t now = millis();
  if (now - poseStarted >= kPoses[poseIndex].durationMs) {
    poseIndex = (poseIndex + 1) % (sizeof(kPoses) / sizeof(kPoses[0]));
    const Pose &pose = kPoses[poseIndex];
    drawFace(pose.gaze, pose.eyeHeight, pose.smile);
    poseStarted = now;
  }
  delay(1);
}
