
#include <Arduino.h>
#include <M5Cardputer.h>
#include <math.h>

// ============================================================
// ABYSS.DRUM.exe - CHIPSCREAM v2
// Target: M5Stack Cardputer ADV
// Audio: PCM mono, 22050 Hz, 16-bit
// ============================================================

static constexpr uint32_t SAMPLE_RATE = 22050;
static constexpr int AUDIO_BLOCK = 256;
static constexpr int TRACKS = 8;
static constexpr int STEPS = 16;
static constexpr int VOICE_COUNT = 12;

static constexpr uint16_t COL_BG      = 0x0841;
static constexpr uint16_t COL_PANEL   = 0x10A2;
static constexpr uint16_t COL_WHITE   = 0xFFFF;
static constexpr uint16_t COL_GREY    = 0x8410;
static constexpr uint16_t COL_CYAN    = 0x07FF;
static constexpr uint16_t COL_PINK    = 0xF81F;
static constexpr uint16_t COL_YELLOW  = 0xFFE0;
static constexpr uint16_t COL_GREEN   = 0x07E0;
static constexpr uint16_t COL_RED     = 0xF800;

static const char* trackNames[TRACKS] = {
  "KICK", "SNAR", "HAT ", "OPEN",
  "CLAP", "TOM ", "BASS", "LEAD"
};

static const char stepKeys[STEPS] = {
  'q','w','e','r','t','y','u','i',
  'o','p','a','s','d','f','g','h'
};

static bool pattern[TRACKS][STEPS] = {};
static bool playing = false;
static bool fxEnabled = true;
static bool muted[TRACKS] = {};
static int selectedTrack = 0;
static int bpm = 180;
static int currentStep = 0;
static int waveform = 0;

static int16_t audioBuffer[AUDIO_BLOCK];
static uint64_t sampleCounter = 0;
static uint64_t nextStepSample = 0;

struct Voice {
  bool active;
  uint8_t type;
  float phase;
  float frequency;
  float amplitude;
  uint32_t age;
  uint32_t length;
};

static Voice voices[VOICE_COUNT];

static uint32_t noiseSeed = 0x12345678;

static uint32_t randomNoise() {
  noiseSeed ^= noiseSeed << 13;
  noiseSeed ^= noiseSeed >> 17;
  noiseSeed ^= noiseSeed << 5;
  return noiseSeed;
}

static float noiseSample() {
  return ((int32_t)(randomNoise() & 0xFFFF) - 32768) / 32768.0f;
}

static void startVoice(uint8_t type, float frequency,
                       float amplitude, uint32_t length) {
  for (int i = 0; i < VOICE_COUNT; i++) {
    if (!voices[i].active) {
      voices[i].active = true;
      voices[i].type = type;
      voices[i].phase = 0.0f;
      voices[i].frequency = frequency;
      voices[i].amplitude = amplitude;
      voices[i].age = 0;
      voices[i].length = length;
      return;
    }
  }

  // Reuse the oldest voice if all slots are occupied.
  int oldest = 0;
  for (int i = 1; i < VOICE_COUNT; i++) {
    if (voices[i].age > voices[oldest].age) oldest = i;
  }

  voices[oldest] = {
    true, type, 0.0f, frequency, amplitude, 0, length
  };
}

static float oscillator(float phase, int type) {
  if (type == 0) {
    return phase < 0.5f ? 1.0f : -1.0f; // Square
  }

  if (type == 1) {
    return 1.0f - 4.0f * fabsf(phase - 0.5f); // Triangle
  }

  if (type == 2) {
    return 2.0f * phase - 1.0f; // Saw
  }

  return sinf(phase * 6.2831853f);
}

static float voiceSample(Voice &v) {
  if (!v.active) return 0.0f;

  float t = (float)v.age / (float)v.length;
  if (t >= 1.0f) {
    v.active = false;
    return 0.0f;
  }

  float env = 1.0f - t;
  float out = 0.0f;

  switch (v.type) {
    case 0: { // KICK
      float freq = 48.0f + 125.0f * expf(-t * 12.0f);
      v.phase += freq / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;
      out = sinf(v.phase * 6.2831853f) * env * env;
      break;
    }

    case 1: // SNARE
      v.phase += v.frequency / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;
      out = (noiseSample() * 0.75f +
             sinf(v.phase * 6.2831853f) * 0.25f) * env;
      break;

    case 2: // CLOSED HAT
    case 3: // OPEN HAT
      out = noiseSample() * env;
      break;

    case 4: // CLAP
      out = noiseSample() * env *
            (fmodf((float)v.age, 900.0f) < 130.0f ? 1.0f : 0.25f);
      break;

    case 5: { // TOM
      float freq = v.frequency * (1.0f - t * 0.65f);
      v.phase += freq / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;
      out = sinf(v.phase * 6.2831853f) * env;
      break;
    }

    case 6: // BASS
    case 7: { // LEAD
      int wave = (v.type == 6) ? 0 : waveform;
      v.phase += v.frequency / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;
      out = oscillator(v.phase, wave) * env;
      break;
    }
  }

  v.age++;
  return out * v.amplitude;
}

static void triggerStep(int step) {
  if (pattern[0][step] && !muted[0])
    startVoice(0, 55, 0.95f, 4200);

  if (pattern[1][step] && !muted[1])
    startVoice(1, 180, 0.65f, 5000);

  if (pattern[2][step] && !muted[2])
    startVoice(2, 9000, 0.35f, 1100);

  if (pattern[3][step] && !muted[3])
    startVoice(3, 7000, 0.38f, 6500);

  if (pattern[4][step] && !muted[4])
    startVoice(4, 1200, 0.55f, 3500);

  if (pattern[5][step] && !muted[5])
    startVoice(5, 145, 0.65f, 6000);

  // C minor / Eb / F / G / Bb
  static const float bassNotes[8] = {
    65.41f, 77.78f, 87.31f, 98.00f,
    116.54f, 98.00f, 87.31f, 77.78f
  };

  static const float leadNotes[8] = {
    261.63f, 311.13f, 392.00f, 466.16f,
    523.25f, 466.16f, 392.00f, 311.13f
  };

  if (pattern[6][step] && !muted[6])
    startVoice(6, bassNotes[step % 8], 0.55f, 9000);

  if (pattern[7][step] && !muted[7])
    startVoice(7, leadNotes[step % 8], 0.28f, 6500);
}

static void renderAudioBlock() {
  uint64_t samplesPerStep =
    ((uint64_t)SAMPLE_RATE * 60ULL) / ((uint64_t)bpm * 4ULL);

  for (int i = 0; i < AUDIO_BLOCK; i++) {
    if (playing && sampleCounter >= nextStepSample) {
      triggerStep(currentStep);
      currentStep = (currentStep + 1) % STEPS;
      nextStepSample += samplesPerStep;
    }

    float mix = 0.0f;

    for (int v = 0; v < VOICE_COUNT; v++) {
      if (voices[v].active) mix += voiceSample(voices[v]);
    }

    if (fxEnabled) {
      // Saturation + crude bitcrush.
      mix = tanhf(mix * 2.8f);
      mix = roundf(mix * 48.0f) / 48.0f;
    }

    mix *= 0.72f;
    if (mix > 1.0f) mix = 1.0f;
    if (mix < -1.0f) mix = -1.0f;

    audioBuffer[i] = (int16_t)(mix * 32767.0f);
    sampleCounter++;
  }
}

static void loadDemoPattern() {
  memset(pattern, 0, sizeof(pattern));

  // Chaotic chiptune screamo starter.
  for (int i = 0; i < STEPS; i += 4) pattern[0][i] = true;
  pattern[0][7] = true;
  pattern[0][14] = true;

  pattern[1][4] = true;
  pattern[1][12] = true;
  pattern[1][15] = true;

  for (int i = 0; i < STEPS; i += 2) pattern[2][i] = true;
  pattern[3][7] = true;
  pattern[3][15] = true;

  pattern[4][5] = true;
  pattern[4][13] = true;

  pattern[5][3] = true;
  pattern[5][11] = true;

  pattern[6][0] = true;
  pattern[6][3] = true;
  pattern[6][6] = true;
  pattern[6][8] = true;
  pattern[6][11] = true;
  pattern[6][14] = true;

  pattern[7][0] = true;
  pattern[7][5] = true;
  pattern[7][7] = true;
  pattern[7][10] = true;
  pattern[7][12] = true;
  pattern[7][15] = true;
}

static void clearSelectedTrack() {
  for (int i = 0; i < STEPS; i++)
    pattern[selectedTrack][i] = false;
}

static void drawUI() {
  auto &d = M5Cardputer.Display;
  d.fillScreen(COL_BG);

  d.setTextSize(1);
  d.setTextColor(COL_CYAN, COL_BG);
  d.drawString("ABYSS.DRUM // CHIPSCREAM", 4, 3);

  d.setTextColor(COL_YELLOW, COL_BG);
  d.drawString(String(bpm) + " BPM", 177, 3);

  d.drawFastHLine(4, 15, 232, COL_GREY);

  for (int row = 0; row < TRACKS; row++) {
    int y = 20 + row * 13;

    uint16_t labelColor = (row == selectedTrack)
      ? COL_PINK : COL_WHITE;

    if (muted[row]) labelColor = COL_GREY;

    d.setTextColor(labelColor, COL_BG);
    d.drawString(trackNames[row], 4, y);

    for (int col = 0; col < STEPS; col++) {
      int x = 43 + col * 11;
      uint16_t color = COL_PANEL;

      if (pattern[row][col]) {
        color = (row < 6) ? COL_CYAN : COL_PINK;
      }

      if (playing && col == currentStep) {
        color = COL_YELLOW;
      }

      d.fillRect(x, y, 8, 9, color);
      d.drawRect(x, y, 8, 9, COL_GREY);
    }
  }

  d.drawFastHLine(4, 126, 232, COL_GREY);

  d.setTextColor(playing ? COL_GREEN : COL_RED, COL_BG);
  d.drawString(playing ? "PLAY" : "STOP", 4, 128);

  d.setTextColor(COL_WHITE, COL_BG);
  d.drawString("Z:PLAY  1-8:TRACK  +/-:BPM", 43, 128);
}

static void handleKey(char key) {
  if (key >= 'A' && key <= 'Z') key += 32;

  if (key == 'z' || key == ' ') {
    playing = !playing;

    if (playing) {
      currentStep = 0;
      nextStepSample = sampleCounter;
    } else {
      for (int i = 0; i < VOICE_COUNT; i++)
        voices[i].active = false;
    }
    return;
  }

  if (key >= '1' && key <= '8') {
    selectedTrack = key - '1';
    return;
  }

  if (key == '+' || key == '=') {
    bpm += 5;
    if (bpm > 240) bpm = 240;
    return;
  }

  if (key == '-') {
    bpm -= 5;
    if (bpm < 60) bpm = 60;
    return;
  }

  if (key == 'c') {
    clearSelectedTrack();
    return;
  }

  if (key == 'm') {
    muted[selectedTrack] = !muted[selectedTrack];
    return;
  }

  if (key == 'f') {
    fxEnabled = !fxEnabled;
    return;
  }

  if (key == 'v') {
    loadDemoPattern();
    return;
  }

  if (key == 'n') {
    waveform = (waveform + 1) % 3;
    return;
  }

  for (int i = 0; i < STEPS; i++) {
    if (key == stepKeys[i]) {
      pattern[selectedTrack][i] = !pattern[selectedTrack][i];
      return;
    }
  }
}

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);

  M5Cardputer.Display.setRotation(1);
  M5Cardputer.Display.setTextSize(1);
  M5Cardputer.Display.fillScreen(COL_BG);

  M5Cardputer.Speaker.begin();

  memset(voices, 0, sizeof(voices));
  loadDemoPattern();

  drawUI();
}

void loop() {
  M5Cardputer.update();

  if (M5Cardputer.Keyboard.isChange() &&
      M5Cardputer.Keyboard.isPressed()) {
    auto state = M5Cardputer.Keyboard.keysState();

    for (auto key : state.word) {
      handleKey(key);
    }
  }

  // Only refill the PCM buffer after the previous block has finished.
  if (!M5Cardputer.Speaker.isPlaying(0)) {
    renderAudioBlock();
    M5Cardputer.Speaker.playRaw(
      audioBuffer,
      AUDIO_BLOCK,
      SAMPLE_RATE,
      false,
      1,
      0,
      false
    );
  }

  static uint32_t lastDraw = 0;
  if (millis() - lastDraw >= 90) {
    drawUI();
    lastDraw = millis();
  }
}
