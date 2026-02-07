/* * =================================================================
 * ПРОЕКТ: CyberSolder Pro HUD
 * РАЗРАБОТЧИК: Doskhan
 * ОПИСАНИЕ: Профессиональная паяльная станция T12 на ESP32.
 * ФУНКЦИИ: PID, Энкодер, MOSFET IRF3708, Voltage Monitor.
 * =================================================================
 */

#include <Adafruit_GC9A01A.h>
#include <Adafruit_GFX.h>
#include <SPI.h>
#include "AiEsp32RotaryEncoder.h"
#include <PID_v1.h>

// --- Назначение пинов ---
#define TFT_CS     5
#define TFT_DC     2
#define TFT_RST    4
#define MOSFET_PIN 27
#define SENSOR_PIN 34 // Температура жала
#define VOLT_PIN   35 // Мониторинг 24V
#define ENC_A      32
#define ENC_B      33
#define ENC_SW     25

// --- Настройки PID ---
double Kp = 2.5, Ki = 5.0, Kd = 1.0; 
double currentTemp, outputPower, setTemp;
PID myPID(&currentTemp, &outputPower, &setTemp, Kp, Ki, Kd, DIRECT);

// --- Инициализация объектов ---
Adafruit_GC9A01A tft = Adafruit_GC9A01A(TFT_CS, TFT_DC, TFT_RST);
AiEsp32RotaryEncoder encoder = AiEsp32RotaryEncoder(ENC_A, ENC_B, ENC_SW, -1, 4);

// --- Палитра Cyberpunk ---
#define CYBER_BG       0x0000 
#define CYBER_CYAN     0x07FF 
#define CYBER_PINK     0xF81F 
#define CYBER_GREEN    0x07E0 
#define CYBER_YELLOW   0xFFE0 
#define CYBER_DKGREY   0x2104 
#define CYBER_WHITE    0xFFFF
#define CYBER_RED      0xF800 

// --- Глобальные переменные ---
bool isWorking = false;
float systemVoltage = 0.0;
unsigned long lastUpdate = 0;
unsigned long lastPIDTick = 0;

// --- Прототипы функций (ОБЯЗАТЕЛЬНО для PlatformIO) ---
void drawInterface();
void updateDisplay();
void drawSegmentedBar(int x, int y, int w, int h, int val, uint16_t color);
void IRAM_ATTR readEncoderISR() { encoder.readEncoder_ISR(); }

void setup() {
    Serial.begin(115200);
    
    // 1. Дисплей
    tft.begin();
    tft.setRotation(0); 
    tft.fillScreen(CYBER_BG);

    // 2. Силовая часть (PWM)
    ledcSetup(0, 5000, 8); // Канал 0, 5кГц, 8 бит
    ledcAttachPin(MOSFET_PIN, 0);

    // 3. Энкодер
    encoder.begin();
    encoder.setup(readEncoderISR);
    encoder.setBoundaries(0, 450, false); 
    encoder.setEncoderValue(300); // По умолчанию 300C

    // 4. PID регулятор
    setTemp = 300;
    myPID.SetMode(AUTOMATIC);
    myPID.SetOutputLimits(0, 255);

    drawInterface();
}

void loop() {
    // Работа с энкодером
    if (encoder.encoderChanged()) {
        setTemp = encoder.readEncoder();
    }
    if (encoder.isEncoderButtonClicked()) {
        isWorking = !isWorking; // Вкл/Выкл паяльника
    }

    // Чтение датчиков и расчет PID (каждые 100мс)
    if (millis() - lastPIDTick > 100) {
        // Чтение температуры (требуется калибровка под твой ОУ)
        int rawTemp = analogRead(SENSOR_PIN);
        currentTemp = map(rawTemp, 0, 4095, 20, 550); 

        // Чтение напряжения (делитель 30к / 4.7к)
        int rawVolt = analogRead(VOLT_PIN);
        systemVoltage = (rawVolt / 4095.0 * 3.3) * ((30.0 + 4.7) / 4.7);

        if (isWorking) {
            myPID.Compute();
            ledcWrite(0, (int)outputPower);
        } else {
            ledcWrite(0, 0);
            outputPower = 0;
        }
        lastPIDTick = millis();
    }

    // Обновление графики (каждые 500мс)
    if (millis() - lastUpdate > 500) {
        updateDisplay();
        lastUpdate = millis();
    }
}

// --- Отрисовка статического HUD ---
void drawInterface() {
    int centerX = 120, centerY = 120;
    tft.drawFastVLine(centerX, 20, 200, CYBER_DKGREY);
    tft.drawFastHLine(20, centerY, 200, CYBER_DKGREY);
    for(int r=116; r<119; r++) tft.drawCircle(centerX, centerY, r, CYBER_DKGREY);
    
    tft.fillRect(0, 100, 240, 40, CYBER_BG); 
    tft.fillRect(100, 0, 40, 240, CYBER_BG); 
    
    tft.setTextSize(1);
    tft.setTextColor(CYBER_CYAN);   tft.setCursor(85, 25);  tft.print("HEAT_LINK");
    tft.setTextColor(CYBER_PINK);   tft.setCursor(85, 210); tft.print("SYSTEM_V");
    tft.setTextColor(CYBER_GREEN);  tft.setCursor(15, 115); tft.print("PWR");
    tft.setTextColor(CYBER_YELLOW); tft.setCursor(200, 115);tft.print("MODE");
}

// --- Обновление динамических данных ---
void updateDisplay() {
    // Цветовая индикация тревоги
    uint16_t ironCol = (currentTemp > 420) ? CYBER_RED : CYBER_CYAN;
    String statusStr = isWorking ? (abs(setTemp - currentTemp) < 5 ? "READY" : "HEAT") : "SLEEP";
    uint16_t statusCol = (statusStr == "HEAT") ? CYBER_YELLOW : (statusStr == "READY") ? CYBER_GREEN : CYBER_DKGREY;

    // Секция Температуры (IRON)
    tft.fillRect(50, 45, 140, 50, CYBER_BG); 
    tft.setTextColor(ironCol); tft.setTextSize(1);
    tft.setCursor(125, 45); tft.printf("SET: %d", (int)setTemp);
    tft.setTextColor(CYBER_WHITE); tft.setTextSize(5);
    tft.setCursor(65, 55); tft.printf("%d", (int)currentTemp);
    
    int pwrPercent = map((int)outputPower, 0, 255, 0, 100);
    drawSegmentedBar(60, 95, 120, 6, pwrPercent, ironCol);

    // Секция Напряжения (VOLTS)
    tft.fillRect(60, 155, 120, 40, CYBER_BG);
    tft.setTextColor(CYBER_WHITE); tft.setTextSize(4);
    tft.setCursor(65, 155); tft.printf("%.1f", systemVoltage); 
    tft.setTextColor(CYBER_PINK); tft.setTextSize(2);
    tft.setCursor(145, 170); tft.print("V");

    // Нижние инфо-панели
    tft.fillRect(5, 130, 60, 20, CYBER_BG);
    tft.setTextColor(CYBER_GREEN); tft.setTextSize(2);
    tft.setCursor(5, 130); tft.printf("%d%%", pwrPercent);

    tft.fillRect(170, 130, 70, 20, CYBER_BG);
    tft.setTextColor(statusCol); tft.setTextSize(2);
    tft.setCursor(170, 130); tft.print(statusStr);

    // Точка активности нагревателя
    tft.fillCircle(120, 120, 4, (outputPower > 0 ? CYBER_RED : CYBER_DKGREY));
}

// --- Отрисовка сегментированного бара ---
void drawSegmentedBar(int x, int y, int w, int h, int val, uint16_t color) {
    int segments = 12, gap = 2;
    int segW = (w - (segments - 1) * gap) / segments;
    int litSegments = map(val, 0, 100, 0, segments); 
    for (int i = 0; i < segments; i++) {
        uint16_t c = (i < litSegments) ? color : CYBER_DKGREY;
        tft.fillRect(x + i * (segW + gap), y, segW, h, c);
    }
}