/*
  Elevox SBox MkIV  |  STM32F411 firmware: Hook Monitor  |  v0.1.1  (2026-11-25)
  Eframe Infomedia Pvt. Ltd.   BENCH FIRMWARE. Not EN362 certified. Not for boxes on workers.

  WHAT IT DOES
  - Measures both hooks by RC discharge timing (TIM2 input capture), 5 select resistors per hook,
    fits capacitance in pF. 20 readings/s. A hook that cannot be measured is reported as a fault (-1).
  - Alarm: up to 8 ranges (pF, stored in flash). A row matches when hook A AND hook B are inside it.
      1. any Alarm row matches -> alarm (mode HOOK)
      2. else any Safe row matches -> quiet
      3. else, if at least one Safe row exists -> alarm (outside every safe range)
    A hook fault is also an alarm (mode SENSOR). Fast to alarm, quiet only after 1 s of clean readings.
    Alarm switch OFF silences HOOK/SENSOR. Backend /trigger (MANUAL, 10 s) sounds regardless.
  - Active buzzer, 4 on/off patterns. RGB LED shows battery on a 1 s button press.
  - Button on the BUCKLE 2 input (PB4, TP11 to TP13): 1 s = battery LED (red < 20 %, yellow < 60 %,
    green >= 60 %), 3 s = soft-off / on. Soft-off: STM32 in STOP mode, ESP Wi-Fi off.
    The box starts ON when the battery is connected.

  HARDWARE (SBox MkIV Rev A1 sheet)
    Hook A: sense PA1 (TIM2_CH2), select PA2..PA6 = 3.3k, 20k, 100k, 200k, 680k, 200 pF node
    Hook B: sense PB10 (TIM2_CH3), select PB0, PB1, PB12, PB13, PB14
    VBAT_SNS PA0 (VBAT/2). Buzzer PA8 (HIGH = on). RGB common anode PB8 R, PB9 G, PB5 B (LOW = on).
    Status LED PC13 (LOW = on). Link USART1 PA9 TX / PA10 RX to the ESP-07S, 115200 8E1.

  ARDUINO IDE: STM32duino core ("STM32 MCU based boards"), Generic STM32F4 series,
  Board part number BlackPill F411CE, keep 25 MHz HSE. U(S)ART support: Enabled (generic Serial).
  Written for STM32duino core 3.1.0 (UART class is Uart).
  Export the .bin (Sketch > Export Compiled Binary) and flash it from the page's Update tab.

  LINK FRAMES: see the ESP sketch header. Values on the link are pF x 10 (integer).
  v0.1.1 DEBUG MODE ($D,1 from the ESP, off at power-up): before each $V the STM32 sends
    $W,a1..a5,b1..b5 = per-circuit discharge time, raw TIM2 ticks (96 MHz, 10.4 ns), circuits 3.3k 20k 100k
    200k 680k. Only processing: median of that circuit's 16 shots (0 = timeout). The pF reading is unchanged.
*/

#include <stdarg.h>
#include <IWatchdog.h>
#include <EEPROM.h>                                           // brings in the buffered flash helpers
#include "stm32yyxx_ll_adc.h"

extern "C" void SystemClock_Config(void);

// ------------------------------------------------------------------ types (declared before use)
enum Mode : uint8_t { M_NONE = 0, M_HOOK = 1, M_MANUAL = 2, M_SENSOR = 3 };

struct Range  { uint8_t t; int32_t a1, a2, b1, b2; };          // t: 0 safe, 1 alarm; values pF x 10
struct Config { uint32_t magic; uint8_t en, snd, n, pad; Range r[8]; uint32_t sum; };
struct HookHw { GPIO_TypeDef *sPort; uint8_t sPin; uint32_t ccFlag; volatile uint32_t *ccr; GPIO_TypeDef *selPort[5]; uint8_t selPin[5]; };

// ------------------------------------------------------------------ settings
static const char    *FW_VERSION   = "0.1.1";
static const float    R_SEL[5]     = {3300.0f, 20000.0f, 100000.0f, 200000.0f, 680000.0f};
static const float    LN_K[2]      = {0.92f, 0.92f};   // ln(V0/Vth) per hook. RECALIBRATE on the PCB.
static const uint32_t T_OFS_TICKS  = 4;                // fixed start latency in timer ticks
static const uint8_t  SWEEPS       = 16;               // shots per channel per reading (median)
static const uint32_t FRAME_MS     = 50;               // 20 readings/s
static const float    C_MIN_PF     = 100.0f, C_MAX_PF = 10000.0f;   // outside = fault
static const uint32_t CLEAR_MS     = 1000;             // quiet only after 1 s of clean readings
static const uint32_t MANUAL_MS    = 10000;            // backend /trigger pulse
static const uint32_t OFF_MAGIC    = 0xE1E70FF0UL;     // RTC backup register flag: boot into soft-off
static const uint32_t CFG_MAGIC    = 0xE1E70001UL;
static const uint8_t  MAX_RANGES   = 8;

static const uint32_t PIN_BTN = PB4, PIN_BUZ = PA8, PIN_R = PB8, PIN_G = PB9, PIN_B = PB5, PIN_STAT = PC13, PIN_VBAT = PA0;

// Battery: generic 1S Li-ion open-circuit curve (mV -> %). Refit from a logged discharge.
static const uint16_t BATT_MV[]  = {3270, 3610, 3690, 3710, 3730, 3750, 3770, 3790, 3800, 3820, 3840, 3850, 3870, 3910, 3950, 3980, 4020, 4080, 4110, 4150, 4200};
static const uint8_t  BATT_PCT[] = {0, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95, 100};

// ------------------------------------------------------------------ globals
Uart Link(PA10, PA9);                                          // USART1 RX PA10, TX PA9 (core 3.x class name; was HardwareSerial in 2.x)
HookHw HK[2];
uint32_t tickHz = 96000000UL;

Config cfg;
int32_t hookA10 = -1, hookB10 = -1;            // last reading, pF x 10, -1 = fault
Mode mode = M_SENSOR;
bool sounding = false;
uint32_t lastUnsafeMs = 0, manualUntil = 0, testUntil = 0, battShowUntil = 0;
uint8_t testSnd = 0;
uint16_t battMv = 0; uint8_t battPct = 0;
char rx[320]; uint16_t rxLen = 0;
bool dbg = false;                              // v0.1.1 debug mode, off at power-up
uint32_t medT[2][5];                           // v0.1.1 last per-circuit median ticks

// ------------------------------------------------------------------ GPIO register helpers (speed-critical)
static inline void gpioMode(GPIO_TypeDef *g, uint8_t pin, uint32_t m) { g->MODER = (g->MODER & ~(3UL << (pin * 2))) | (m << (pin * 2)); }
static inline void gpioAf(GPIO_TypeDef *g, uint8_t pin, uint32_t af) {
  volatile uint32_t *r = &g->AFR[pin >> 3];
  *r = (*r & ~(0xFUL << ((pin & 7) * 4))) | (af << ((pin & 7) * 4));
}
#define GM_IN  0UL
#define GM_OUT 1UL
#define GM_AF  2UL

// ------------------------------------------------------------------ link
void linkSend(const char *fmt, ...) {
  char body[300];
  va_list ap; va_start(ap, fmt); vsnprintf(body, sizeof(body), fmt, ap); va_end(ap);
  uint8_t x = 0;
  for (const char *p = body; *p; p++) x ^= (uint8_t)*p;
  Link.print('$'); Link.print(body); Link.print('*');
  if (x < 16) Link.print('0');
  Link.print(x, HEX); Link.print('\n');
}

void sendCfg() {
  char b[300]; int p = snprintf(b, sizeof(b), "K,%u,%u,%u", cfg.en, cfg.snd, cfg.n);
  for (uint8_t i = 0; i < cfg.n && p < (int)sizeof(b); i++)
    p += snprintf(b + p, sizeof(b) - p, ",%u,%ld,%ld,%ld,%ld", cfg.r[i].t, (long)cfg.r[i].a1, (long)cfg.r[i].a2, (long)cfg.r[i].b1, (long)cfg.r[i].b2);
  linkSend("%s", b);
}

// ------------------------------------------------------------------ config in flash (EEPROM emulation, last sector)
uint32_t cfgSum(const Config &c) {
  const uint8_t *p = (const uint8_t *)&c; uint32_t s = 0x1234;
  for (size_t i = 0; i < offsetof(Config, sum); i++) s = s * 31 + p[i];
  return s;
}

void cfgDefaults() { memset(&cfg, 0, sizeof(cfg)); cfg.magic = CFG_MAGIC; cfg.en = 1; cfg.snd = 1; cfg.n = 0; }

void cfgLoad() {
  eeprom_buffer_fill();
  uint8_t *p = (uint8_t *)&cfg;
  for (size_t i = 0; i < sizeof(cfg); i++) p[i] = eeprom_buffered_read_byte(i);
  if (cfg.magic != CFG_MAGIC || cfg.sum != cfgSum(cfg) || cfg.n > MAX_RANGES || cfg.snd > 3) cfgDefaults();
}

void cfgSave() {                                               // erases a flash sector: CPU stalls ~1-2 s
  cfg.magic = CFG_MAGIC; cfg.sum = cfgSum(cfg);
  uint8_t *p = (uint8_t *)&cfg;
  for (size_t i = 0; i < sizeof(cfg); i++) eeprom_buffered_write_byte(i, p[i]);
  IWatchdog.reload();
  eeprom_buffer_flush();
  IWatchdog.reload();
}

// ------------------------------------------------------------------ link commands from the ESP
void handleFrame(char *line) {
  char *star = strrchr(line, '*');
  if (line[0] != '$' || !star) return;
  uint8_t x = 0;
  for (char *p = line + 1; p < star; p++) x ^= (uint8_t)*p;
  if ((uint8_t)strtol(star + 1, nullptr, 16) != x) return;
  *star = 0;
  int32_t v[2 + 5 * MAX_RANGES]; uint8_t n = 0;
  for (char *p = strchr(line, ','); p && n < sizeof(v) / sizeof(v[0]); p = strchr(p + 1, ',')) v[n++] = strtol(p + 1, nullptr, 10);
  switch (line[1]) {
    case 'G': sendCfg(); break;
    case 'A': if (n >= 2) { cfg.en = v[0] ? 1 : 0; cfg.snd = (uint8_t)constrain((int)v[1], 0, 3); cfgSave(); } sendCfg(); break;
    case 'T': if (n >= 1) { testSnd = (uint8_t)constrain((int)v[0], 0, 3); testUntil = millis() + 2000; } break;
    case 'M': manualUntil = (n >= 1 && v[0]) ? millis() + MANUAL_MS : 0; break;
    case 'D': dbg = n >= 1 && v[0]; break;
    case 'R': {
      if (n < 1 || v[0] < 0 || v[0] > MAX_RANGES || n < 1 + 5 * v[0]) { sendCfg(); break; }
      Config c = cfg; c.n = (uint8_t)v[0];
      for (uint8_t i = 0; i < c.n; i++) {
        int32_t *r = v + 1 + 5 * i;
        if (r[1] > r[2] || r[3] > r[4]) { sendCfg(); return; }
        c.r[i] = {(uint8_t)(r[0] ? 1 : 0), r[1], r[2], r[3], r[4]};
      }
      cfg = c; cfgSave(); sendCfg();
      break;
    }
  }
}

void linkPump() {
  while (Link.available()) {
    char c = (char)Link.read();
    if (c == '$') rxLen = 0;
    if (c == '\n' || c == '\r') { if (rxLen) { rx[rxLen] = 0; handleFrame(rx); rxLen = 0; } }
    else if (rxLen < sizeof(rx) - 1) rx[rxLen++] = c;
    else rxLen = 0;
  }
}

// ------------------------------------------------------------------ hook measurement
void hookPinsIdle() {
  for (uint8_t h = 0; h < 2; h++) {
    gpioMode(HK[h].sPort, HK[h].sPin, GM_IN);
    for (uint8_t i = 0; i < 5; i++) gpioMode(HK[h].selPort[i], HK[h].selPin[i], GM_IN);
  }
}

void hookInit() {
  // Pins: enable clocks through pinMode, then drive everything by register.
  const uint32_t aSel[5] = {PA2, PA3, PA4, PA5, PA6}, bSel[5] = {PB0, PB1, PB12, PB13, PB14};
  pinMode(PA1, INPUT); pinMode(PB10, INPUT);
  for (uint8_t i = 0; i < 5; i++) { pinMode(aSel[i], INPUT); pinMode(bSel[i], INPUT); }
  HK[0] = {GPIOA, 1, TIM_SR_CC2IF, &TIM2->CCR2, {GPIOA, GPIOA, GPIOA, GPIOA, GPIOA}, {2, 3, 4, 5, 6}};
  HK[1] = {GPIOB, 10, TIM_SR_CC3IF, &TIM2->CCR3, {GPIOB, GPIOB, GPIOB, GPIOB, GPIOB}, {0, 1, 12, 13, 14}};
  gpioAf(GPIOA, 1, 1);                                        // AF1 = TIM2_CH2
  gpioAf(GPIOB, 10, 1);                                       // AF1 = TIM2_CH3
  for (uint8_t h = 0; h < 2; h++) {
    HK[h].sPort->OSPEEDR |= 3UL << (HK[h].sPin * 2);
    for (uint8_t i = 0; i < 5; i++) HK[h].selPort[i]->OSPEEDR |= 3UL << (HK[h].selPin[i] * 2);
  }
  // TIM2: free-running 32-bit counter, CH2 and CH3 capture falling edges.
  __HAL_RCC_TIM2_CLK_ENABLE();
  TIM2->CR1 = 0; TIM2->PSC = 0; TIM2->ARR = 0xFFFFFFFFUL; TIM2->EGR = TIM_EGR_UG;
  TIM2->CCMR1 = (TIM2->CCMR1 & ~(TIM_CCMR1_CC2S | TIM_CCMR1_IC2F | TIM_CCMR1_IC2PSC)) | TIM_CCMR1_CC2S_0;
  TIM2->CCMR2 = (TIM2->CCMR2 & ~(TIM_CCMR2_CC3S | TIM_CCMR2_IC3F | TIM_CCMR2_IC3PSC)) | TIM_CCMR2_CC3S_0;
  TIM2->CCER = TIM_CCER_CC2P | TIM_CCER_CC2E | TIM_CCER_CC3P | TIM_CCER_CC3E;
  TIM2->CR1 = TIM_CR1_CEN;
  uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
  tickHz = ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) ? pclk1 : 2 * pclk1;
  hookPinsIdle();
}

// One shot: charge the node, release it to the capture input, discharge through one select resistor.
// Returns the discharge time in timer ticks, 0 on timeout (1 ms).
uint32_t shot(const HookHw &h, uint8_t sel) {
  GPIO_TypeDef *sp = h.selPort[sel]; uint8_t sn = h.selPin[sel];
  h.sPort->BSRR = 1UL << h.sPin;                              // sense HIGH
  gpioMode(h.sPort, h.sPin, GM_OUT);
  delayMicroseconds(5);
  sp->BSRR = 1UL << (sn + 16);                                // select pin will drive LOW
  __disable_irq();
  gpioMode(h.sPort, h.sPin, GM_AF);                           // sense -> TIM2 capture input
  TIM2->SR = ~h.ccFlag;
  uint32_t t0 = TIM2->CNT;
  gpioMode(sp, sn, GM_OUT);                                   // start discharge
  __enable_irq();
  uint32_t lim = tickHz / 1000, t = 0;
  while (!(TIM2->SR & h.ccFlag)) { if (TIM2->CNT - t0 > lim) break; }
  if (TIM2->SR & h.ccFlag) t = *h.ccr - t0;
  gpioMode(sp, sn, GM_IN);
  gpioMode(h.sPort, h.sPin, GM_IN);
  return t;
}

uint32_t median(uint32_t *v, uint8_t n) {                     // small insertion sort
  for (uint8_t i = 1; i < n; i++) { uint32_t k = v[i]; int8_t j = i - 1; while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; } v[j + 1] = k; }
  return v[n / 2];
}

// Weighted least squares of 1/t against 1/R (relative-error weights). C = 1 / (slope * ln_k).
int32_t fitHook(const uint32_t *tk, float lnk) {
  double sw = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
  for (uint8_t i = 0; i < 5; i++) {
    if (tk[i] <= T_OFS_TICKS) return -1;
    if (i && tk[i] <= tk[i - 1]) return -1;                    // must rise with R
    double t = (double)(tk[i] - T_OFS_TICKS) / tickHz, x = 1.0 / R_SEL[i], y = 1.0 / t, w = t * t;
    sw += w; sx += w * x; sy += w * y; sxx += w * x * x; sxy += w * x * y;
  }
  double den = sw * sxx - sx * sx;
  if (den <= 0) return -1;
  double slope = (sw * sxy - sx * sy) / den;
  if (slope <= 0) return -1;
  double cpf = 1e12 / (slope * lnk);
  if (cpf < C_MIN_PF || cpf > C_MAX_PF) return -1;
  return (int32_t)(cpf * 10.0 + 0.5);
}

void measureHooks() {
  static uint32_t buf[2][5][SWEEPS];
  uint8_t miss[2][5] = {{0}};
  for (uint8_t k = 0; k < SWEEPS; k++) {
    for (uint8_t i = 0; i < 5; i++)
      for (uint8_t h = 0; h < 2; h++) { uint32_t t = shot(HK[h], i); buf[h][i][k] = t; if (!t) miss[h][i]++; }
    linkPump();                                               // keep the UART buffer drained
  }
  int32_t out[2];
  for (uint8_t h = 0; h < 2; h++) {
    uint32_t med[5]; bool bad = false;
    for (uint8_t i = 0; i < 5; i++) { if (miss[h][i] > SWEEPS / 4) bad = true; med[i] = median(buf[h][i], SWEEPS); medT[h][i] = med[i]; }
    out[h] = bad ? -1 : fitHook(med, LN_K[h]);
  }
  hookA10 = out[0]; hookB10 = out[1];
}

// ------------------------------------------------------------------ alarm logic
bool inRange(const Range &r, int32_t a, int32_t b) { return a >= r.a1 && a <= r.a2 && b >= r.b1 && b <= r.b2; }

bool rangesUnsafe(int32_t a, int32_t b) {
  bool anySafe = false;
  for (uint8_t i = 0; i < cfg.n; i++) if (cfg.r[i].t && inRange(cfg.r[i], a, b)) return true;
  for (uint8_t i = 0; i < cfg.n; i++) if (!cfg.r[i].t) { anySafe = true; if (inRange(cfg.r[i], a, b)) return false; }
  return anySafe;
}

void evaluate() {
  uint32_t now = millis();
  bool fault = hookA10 < 0 || hookB10 < 0;
  static bool lastFault = false;
  if (fault || rangesUnsafe(hookA10, hookB10)) { lastUnsafeMs = now; lastFault = fault; }
  bool unsafe = lastUnsafeMs && now - lastUnsafeMs < CLEAR_MS;
  if (manualUntil && (int32_t)(now - manualUntil) >= 0) manualUntil = 0;
  if (testUntil && (int32_t)(now - testUntil) >= 0) testUntil = 0;
  mode = unsafe ? (lastFault ? M_SENSOR : M_HOOK) : manualUntil ? M_MANUAL : M_NONE;
  sounding = (unsafe && cfg.en) || manualUntil || testUntil;
}

bool patternOn(uint8_t snd, uint32_t t) {
  switch (snd) {
    case 0: return true;                                      // continuous
    case 1: return t % 200 < 100;                             // fast beep
    case 2: return t % 1000 < 500;                            // slow beep
    default: { uint32_t m = t % 1000; return m < 250 && m % 100 < 50; }   // chirp: 3 short, pause
  }
}

void buzzerUpdate() {
  bool on = sounding && patternOn(testUntil ? testSnd : cfg.snd, millis());
  digitalWrite(PIN_BUZ, on ? HIGH : LOW);
}

void beep(uint16_t ms) { digitalWrite(PIN_BUZ, HIGH); delay(ms); digitalWrite(PIN_BUZ, LOW); }

// ------------------------------------------------------------------ battery + LED
void battRead() {
  static uint32_t acc = 0; static uint8_t cnt = 0;
  uint32_t vref = analogRead(AVREF);
  uint32_t vdda = __LL_ADC_CALC_VREFANALOG_VOLTAGE(vref, LL_ADC_RESOLUTION_12B);
  uint32_t mv = 2UL * __LL_ADC_CALC_DATA_TO_VOLTAGE(vdda, analogRead(PIN_VBAT), LL_ADC_RESOLUTION_12B);
  acc += mv;
  if (++cnt < 8) return;
  battMv = acc / 8; acc = 0; cnt = 0;
  const uint8_t n = sizeof(BATT_MV) / sizeof(BATT_MV[0]);
  if (battMv <= BATT_MV[0]) battPct = 0;
  else if (battMv >= BATT_MV[n - 1]) battPct = 100;
  else for (uint8_t i = 1; i < n; i++) if (battMv < BATT_MV[i]) {
    battPct = BATT_PCT[i - 1] + (uint32_t)(battMv - BATT_MV[i - 1]) * (BATT_PCT[i] - BATT_PCT[i - 1]) / (BATT_MV[i] - BATT_MV[i - 1]);
    break;
  }
}

void rgb(bool r, bool g, bool b) { digitalWrite(PIN_R, r ? LOW : HIGH); digitalWrite(PIN_G, g ? LOW : HIGH); digitalWrite(PIN_B, b ? LOW : HIGH); }

void ledUpdate() {
  if (battShowUntil && (int32_t)(millis() - battShowUntil) < 0) {
    if (battPct < 20) rgb(1, 0, 0); else if (battPct < 60) rgb(1, 1, 0); else rgb(0, 1, 0);
  } else { battShowUntil = 0; rgb(0, 0, 0); }
  digitalWrite(PIN_STAT, millis() % 2000 < 40 ? LOW : HIGH);  // heartbeat
}

// ------------------------------------------------------------------ soft-off
void backupAccess() { __HAL_RCC_PWR_CLK_ENABLE(); HAL_PWR_EnableBkUpAccess(); }

void allQuiet() {
  digitalWrite(PIN_BUZ, LOW); rgb(0, 0, 0); digitalWrite(PIN_STAT, HIGH); hookPinsIdle();
}

void goOff() {                                                 // ON -> OFF: flag + reset, so the watchdog never runs while off
  linkSend("P,0");
  allQuiet();
  rgb(1, 0, 0); beep(400); rgb(0, 0, 0);
  while (digitalRead(PIN_BTN) == LOW) { IWatchdog.reload(); delay(10); }
  delay(50);
  RTC->BKP0R = OFF_MAGIC;
  NVIC_SystemReset();
}

void wakeIsr() {}

void offLoop() {                                               // runs instead of normal operation while off
  RTC->BKP0R = 0;                                              // any reset while off starts the box ON (fail-safe)
  pinMode(PIN_BTN, INPUT);
  pinMode(PIN_BUZ, OUTPUT); digitalWrite(PIN_BUZ, LOW);
  pinMode(PIN_R, INPUT); pinMode(PIN_G, INPUT); pinMode(PIN_B, INPUT); pinMode(PIN_STAT, INPUT);
  Link.begin(115200, SERIAL_8E1);
  delay(5);
  linkSend("P,0");
  Link.flush();
  attachInterrupt(digitalPinToInterrupt(PIN_BTN), wakeIsr, FALLING);
  for (;;) {
    HAL_SuspendTick();
    HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
    SystemClock_Config();
    HAL_ResumeTick();
    uint32_t t0 = millis();
    while (digitalRead(PIN_BTN) == LOW && millis() - t0 < 3000) delay(10);
    if (millis() - t0 >= 3000) {                               // held 3 s: power on
      RTC->BKP0R = 0;
      pinMode(PIN_G, OUTPUT); digitalWrite(PIN_G, LOW);
      beep(80); delay(80); beep(80);
      while (digitalRead(PIN_BTN) == LOW) delay(10);
      NVIC_SystemReset();
    }
  }
}

void buttonUpdate() {
  static uint32_t downMs = 0; static bool shown = false, wasDown = false;
  bool down = digitalRead(PIN_BTN) == LOW;
  uint32_t now = millis();
  if (down && !wasDown) { downMs = now; shown = false; }
  if (down && !shown && now - downMs >= 1000) { shown = true; battShowUntil = now + 3000; }
  if (down && now - downMs >= 3000) goOff();
  wasDown = down;
}

// ------------------------------------------------------------------ setup / loop
void setup() {
  backupAccess();
  if (RTC->BKP0R == OFF_MAGIC) offLoop();                      // never returns

  pinMode(PIN_BUZ, OUTPUT); digitalWrite(PIN_BUZ, LOW);
  pinMode(PIN_R, OUTPUT); pinMode(PIN_G, OUTPUT); pinMode(PIN_B, OUTPUT); rgb(0, 0, 0);
  pinMode(PIN_STAT, OUTPUT); digitalWrite(PIN_STAT, HIGH);
  pinMode(PIN_BTN, INPUT);                                     // R34 10k pull-up, R33 1k + C26 100 nF on the board
  analogReadResolution(12);

  Link.begin(115200, SERIAL_8E1);
  cfgLoad();
  hookInit();
  for (uint8_t i = 0; i < 8; i++) battRead();
  IWatchdog.begin(6000000);                                    // 6 s: covers the flash sector erase in cfgSave()

  battShowUntil = millis() + 2000;                             // power-on: battery colour + two beeps
  beep(60); delay(80); beep(60);
  linkSend("H,%s", FW_VERSION);
  linkSend("P,1");
  sendCfg();
}

void loop() {
  static uint32_t lastFrame = 0, lastBatt = 0;
  uint32_t now = millis();
  IWatchdog.reload();
  linkPump();
  buttonUpdate();
  if (now - lastFrame >= FRAME_MS) {
    lastFrame = now;
    measureHooks();
    evaluate();
    if (dbg) linkSend("W,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu", medT[0][0], medT[0][1], medT[0][2], medT[0][3], medT[0][4],
                      medT[1][0], medT[1][1], medT[1][2], medT[1][3], medT[1][4]);
    linkSend("V,%ld,%ld,%u,%u,%u,%u", (long)hookA10, (long)hookB10, mode, battPct, battMv, (sounding ? 1 : 0) | (cfg.en ? 2 : 0));
  }
  if (now - lastBatt >= 250) { lastBatt = now; battRead(); }
  evaluate();
  buzzerUpdate();
  ledUpdate();
}
