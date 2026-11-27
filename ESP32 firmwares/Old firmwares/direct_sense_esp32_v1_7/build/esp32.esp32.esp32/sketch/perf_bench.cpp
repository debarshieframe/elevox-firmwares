#line 1 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\perf_bench.cpp"
// Host-side microbench for direct-sense ESP32 hot paths.
// Models Arduino String growth (no SSO, realloc to exact new length on every append),
// JSON buffer building, frame median, and RISE discharge occupancy.
// Compile: g++ -O2 -std=c++17 -o perf_bench.exe perf_bench.cpp
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using clk = std::chrono::high_resolution_clock;

static double ns_each(uint64_t ns, int n) { return (double)ns / (double)n; }

// Arduino ESP32 String analog: heap buffer, realloc to exact new length on every append.
struct HeapString {
  char* p = nullptr;
  size_t n = 0, cap = 0;
  ~HeapString() { std::free(p); }
  HeapString& operator=(const HeapString&) = delete;
  void append(const char* s, size_t m) {
    size_t need = n + m + 1;
    if (need > cap) {
      char* np = (char*)std::realloc(p, need);
      if (!np) std::abort();
      p = np;
      cap = need;
    }
    std::memcpy(p + n, s, m);
    n += m;
    p[n] = 0;
  }
  void append(const char* s) { append(s, std::strlen(s)); }
  void append_num(uint32_t v) {
    char t[16];
    int k = std::snprintf(t, sizeof(t), "%u", v);
    append(t, (size_t)k);
  }
  void append_f(float v, int dec) {
    char t[32];
    int k = std::snprintf(t, sizeof(t), "%.*f", dec, (double)v);
    append(t, (size_t)k);
  }
};

struct BufJson {
  char* p;
  size_t n, cap;
  explicit BufJson(char* buf, size_t c) : p(buf), n(0), cap(c) { p[0] = 0; }
  void append(const char* s, size_t m) {
    if (n + m + 1 > cap) m = cap - n - 1;
    std::memcpy(p + n, s, m);
    n += m;
    p[n] = 0;
  }
  void append(const char* s) { append(s, std::strlen(s)); }
  void append_num(uint32_t v) {
    char t[16];
    int k = std::snprintf(t, sizeof(t), "%u", v);
    append(t, (size_t)k);
  }
  void append_f(float v, int dec) {
    char t[32];
    int k = std::snprintf(t, sizeof(t), "%.*f", dec, (double)v);
    append(t, (size_t)k);
  }
};

template <typename J>
static size_t fill_data_json(J& j, int channels, int events) {
  j.append("{\"fw\":\"direct-esp32-v1.8\",\"up\":");
  j.append_num(12345678);
  j.append(",\"sps\":1600,\"rev\":4,\"mhz\":240,\"pins\":[32,33,25,26],\"cfg\":{\"mode\":1,\"ceil\":300,\"samples\":16,\"hz\":400,\"poll\":200,\"median\":true,\"ema\":false,\"alpha\":20,\"band\":3,\"contact\":10,\"cpf\":225,\"fk\":80},\"ch\":[");
  for (int i = 0; i < channels; i++) {
    if (i) j.append(",");
    j.append("{\"valid\":true,\"v\":");
    j.append_f(20480.5f + i, 3);
    j.append(",\"f\":");
    j.append_f(20480.5f + i, 3);
    j.append(",\"b\":");
    j.append_f(20100.0f, 3);
    j.append(",\"p2p\":120,\"af\":5,\"as\":80,\"at\":0,\"mn\":");
    j.append_f(20300.0f, 3);
    j.append(",\"mx\":");
    j.append_f(20600.0f, 3);
    j.append(",\"avg\":");
    j.append_f(20480.0f, 3);
    j.append("}");
  }
  j.append("],\"imu\":{\"ok\":true,\"who\":104,\"rate\":200,\"ovf\":0,\"n\":40,\"mn\":0.980,\"mx\":1.020,\"jk\":2.5,\"mag\":1.001,\"rms\":0.012,\"ax\":0.010,\"ay\":-0.020,\"az\":0.999,\"st\":1,\"fall\":false,\"fallAgo\":0,\"fallFf\":0,\"fallPeak\":0.00,\"cnt\":[0,0,0,0,0],\"rev\":1,\"cfg\":{\"ff\":400,\"ffms\":300,\"imp\":30,\"jerk\":50,\"rash\":50,\"rashms\":2000,\"imuhz\":200}},\"sys\":{\"ok\":true,\"c0\":18,\"c1\":22,\"sn\":8.5,\"ht\":327680,\"hf\":220000,\"hm\":210000,\"ds\":2},\"bat\":{\"ok\":true,\"v\":3.912,\"lo\":3.50,\"cr\":3.30,\"pin\":34},\"wifi\":{\"ap\":true,\"apKeep\":true,\"apSsid\":\"SBox-Direct-abc123\",\"apIp\":\"192.168.4.1\",\"sta\":false,\"staSsid\":\"\",\"staIp\":\"\",\"trying\":false,\"trySsid\":\"\",\"host\":\"sbox-direct-abc123\",\"def\":-1,\"nets\":[]},\"baseAt\":1000,\"rst\":\"power on\",\"ev\":[");
  for (int i = 0; i < events; i++) {
    if (i) j.append(",");
    j.append("[");
    j.append_num((uint32_t)(i + 1));
    j.append(",");
    j.append_num(1000u * (uint32_t)i);
    j.append(",\"boot direct-esp32, reset: power on, CPU 240 MHz, 4 inputs\"]");
  }
  j.append("]}");
  return j.n;
}

static void insertion_sort(uint32_t* b, int f) {
  for (int k = 1; k < f; k++) {
    uint32_t v = b[k];
    int j = k - 1;
    while (j >= 0 && b[j] > v) {
      b[j + 1] = b[j];
      j--;
    }
    b[j + 1] = v;
  }
}

static float frame_median_sorted(uint32_t* b, int f) {
  insertion_sort(b, f);
  return (f & 1) ? (float)b[f / 2] : (b[f / 2 - 1] + b[f / 2]) / 2.0f;
}

static float frame_mean_minmax(const uint32_t* b, int f, uint32_t& p2p) {
  uint32_t lo = b[0], hi = b[0];
  uint64_t t = b[0];
  for (int k = 1; k < f; k++) {
    uint32_t v = b[k];
    if (v < lo) lo = v;
    if (v > hi) hi = v;
    t += v;
  }
  p2p = hi - lo;
  return (float)t / (float)f;
}

int main() {
  const int CH = 4;
  const int HZ = 400;
  const int DISCHARGE_US = 50;
  const int EVENTS = 8;
  const int JSON_N = 4000;
  const int FRAME_N = 200000;
  const int IMU_N = 200000;

  std::printf("direct-sense host microbench\n");
  std::printf("channels=%d  lanyard=%d/s per input  discharge=%d us\n\n", CH, HZ, DISCHARGE_US);

  // --- occupancy model (physics / scheduling, not CPU time on this PC) ---
  uint32_t seq_dis_us = (uint32_t)HZ * CH * DISCHARGE_US;
  uint32_t par_dis_us = (uint32_t)HZ * DISCHARGE_US;
  uint32_t fall_dis_us = (uint32_t)HZ * CH * DISCHARGE_US;
  std::printf("RISE discharge occupancy at %d/s x %d inputs\n", HZ, CH);
  std::printf("  sequential (v1.7): %u us/s  (%.1f%% of 1 s)\n", seq_dis_us, seq_dis_us / 10000.0);
  std::printf("  parallel   (v1.8): %u us/s  (%.1f%% of 1 s)\n", par_dis_us, par_dis_us / 10000.0);
  std::printf("  saving:            %u us/s  (%.1fx fewer discharge waits)\n", seq_dis_us - par_dis_us, (double)seq_dis_us / par_dis_us);
  std::printf("FALL stays sequential (one pin charged at a time): %u us/s (%.1f%%)\n", fall_dis_us, fall_dis_us / 10000.0);
  std::printf("PASSIVE: no discharge wait\n\n");

  std::printf("Interrupt-off timing windows at %d/s x %d\n", HZ, CH);
  std::printf("  sequential: %d /s\n", HZ * CH);
  std::printf("  parallel:   %d /s\n\n", HZ);

  uint32_t interval_seq = 1000000u / (HZ * CH);
  uint32_t interval_par = 1000000u / HZ;
  std::printf("Loop tick interval\n");
  std::printf("  sequential: %u us  (delay(1 ms) overruns; catch-up bursts)\n", interval_seq);
  std::printf("  parallel:   %u us  (delay(1 ms) fits inside the tick)\n\n", interval_par);

  // --- JSON ---
  char buf[12288];
  BufJson warm(buf, sizeof(buf));
  size_t bytes = fill_data_json(warm, CH, EVENTS);

  auto t0 = clk::now();
  size_t heap_copied = 0;
  for (int i = 0; i < JSON_N; i++) {
    HeapString s;
    fill_data_json(s, CH, EVENTS);
    heap_copied += s.n;
  }
  auto t1 = clk::now();
  uint64_t string_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

  t0 = clk::now();
  for (int i = 0; i < JSON_N; i++) {
    BufJson j(buf, sizeof(buf));
    fill_data_json(j, CH, EVENTS);
  }
  t1 = clk::now();
  uint64_t buf_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

  std::printf("/data JSON payload: %zu bytes (%d events, %d channels), %d builds\n", bytes, EVENTS, CH, JSON_N);
  std::printf("  Arduino-like String (realloc every append): %6.1f us each\n", ns_each(string_ns, JSON_N) / 1000.0);
  std::printf("  static buffer:                              %6.1f us each\n", ns_each(buf_ns, JSON_N) / 1000.0);
  std::printf("  speedup: %.1fx  (ESP32 gap is larger: malloc is slower, no SSO)\n\n", (double)string_ns / (double)buf_ns);

  // Full event ring (first poll after boot)
  t0 = clk::now();
  for (int i = 0; i < 500; i++) {
    HeapString s;
    fill_data_json(s, CH, 48);
  }
  t1 = clk::now();
  uint64_t s48 = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
  t0 = clk::now();
  size_t b48 = 0;
  for (int i = 0; i < 500; i++) {
    BufJson j(buf, sizeof(buf));
    b48 = fill_data_json(j, CH, 48);
  }
  t1 = clk::now();
  uint64_t b48ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
  std::printf("First-poll JSON with 48 events: %zu bytes\n", b48);
  std::printf("  String: %6.1f us   buffer: %6.1f us   speedup %.1fx\n\n", ns_each(s48, 500) / 1000.0, ns_each(b48ns, 500) / 1000.0, (double)s48 / (double)b48ns);

  // --- frames ---
  uint32_t raw[64];
  for (int i = 0; i < 16; i++) raw[i] = 20000u + (uint32_t)((i * 37) % 90);

  t0 = clk::now();
  float sink = 0;
  for (int i = 0; i < FRAME_N; i++) {
    uint32_t tmp[16];
    std::memcpy(tmp, raw, sizeof(tmp));
    sink += frame_median_sorted(tmp, 16);
  }
  t1 = clk::now();
  uint64_t med_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

  t0 = clk::now();
  for (int i = 0; i < FRAME_N; i++) {
    uint32_t p2p = 0;
    sink += frame_mean_minmax(raw, 16, p2p);
  }
  t1 = clk::now();
  uint64_t mean_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
  std::printf("finishFrame, 16 samples, %d runs (sink=%.1f)\n", FRAME_N, sink);
  std::printf("  median via insertion sort: %.1f ns\n", ns_each(med_ns, FRAME_N));
  std::printf("  mean via min/max scan:     %.1f ns  (skip sort when filter=mean)\n\n", ns_each(mean_ns, FRAME_N));

  // --- IMU ---
  t0 = clk::now();
  float acc = 0;
  float ax = 0.01f, ay = -0.02f, az = 0.99f, px = 0, py = 0, pz = 1, gx = 0, gy = 0, gz = 1, msq = 0;
  const float dt = 1.0f / 200.0f, ga = dt / 0.5f, ma = dt / 1.0f;
  for (int i = 0; i < IMU_N; i++) {
    ax += 0.00001f;
    float mag = std::sqrt(ax * ax + ay * ay + az * az);
    float jx = ax - px, jy = ay - py, jz = az - pz;
    float jerk = std::sqrt(jx * jx + jy * jy + jz * jz) / dt;
    px = ax;
    py = ay;
    pz = az;
    gx += ga * (ax - gx);
    gy += ga * (ay - gy);
    gz += ga * (az - gz);
    float dx = ax - gx, dy = ay - gy, dz = az - gz;
    msq += ma * ((dx * dx + dy * dy + dz * dz) - msq);
    acc += mag + jerk + std::sqrt(msq);
  }
  t1 = clk::now();
  uint64_t imu_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
  double imu_us = ns_each(imu_ns, IMU_N) / 1000.0;
  std::printf("imuSample (3x sqrtf + filters), %d runs (acc=%.3f)\n", IMU_N, acc);
  std::printf("  %.2f us each  ->  at 200/s: %.2f ms/s (%.3f%% of 1 s on a fast PC; similar fraction on ESP32)\n", imu_us, imu_us * 200.0 / 1000.0, imu_us * 200.0 / 10000.0);
  std::printf("  leave as-is: detectors need mag/rms/jerk every sample\n\n");

  std::printf("Expected on-device effect after firmware changes\n");
  std::printf("  RISE sense time: ~4x less discharge wait (8%% -> ~2%% at 400/s x 4), plus 4x fewer IRQ-off windows\n");
  std::printf("  /data: no heap growth while building JSON; shorter stall of the sensing loop\n");
  std::printf("  Confirm on the ESP32: GET /bench  or Device tab -> Run timing test\n");
  return 0;
}
