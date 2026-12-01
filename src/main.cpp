
#include <Arduino.h>
#include <M5Cardputer.h>
#include <math.h>
#include <string.h>

// ============================================================
// ABYSS.DRUM.exe - CHIPSCREAM v3.1
// M5Stack Cardputer ADV
// 10 tracks / 16 steps / PCM synthesizer
// Landscape UI: 240 x 135
// ============================================================

#define SAMPLE_RATE 22050
#define BLOCK_SIZE 256
#define BUFFER_COUNT 3
#define TRACKS 10
#define STEPS 16
#define VOICE_COUNT 16

// ---------------- COLORS ----------------

static const uint16_t BG     = 0x0841;
static const uint16_t PANEL  = 0x18E3;
static const uint16_t WHITE  = 0xFFFF;
static const uint16_t GREY   = 0x8410;
static const uint16_t CYAN   = 0x07FF;
static const uint16_t PINK   = 0xF81F;
static const uint16_t YELLOW = 0xFFE0;
static const uint16_t GREEN  = 0x07E0;
static const uint16_t RED    = 0xF800;

// ---------------- TRACKS ----------------

static const char* trackNames[TRACKS] = {
  "KICK", "SNAR", "HAT", "OPEN", "CLAP",
  "TOM", "BASS", "LEAD", "NOISE", "SCREAM"
};

static const char stepKeys[STEPS] = {
  'q','w','e','r','t','y','u','i',
  'o','p','a','s','d','f','g','h'
};

// ---------------- SEQUENCER ----------------

bool pattern[TRACKS][STEPS] = {};
bool muted[TRACKS] = {};

bool playing = false;
bool effects = true;

int selectedTrack = 0;
int bpm = 180;
int currentStep = 0;
int waveform = 0;

uint64_t sampleClock = 0;
uint64_t nextStepSample = 0;

// ---------------- AUDIO BUFFERS ----------------

int16_t audioBuffers[BUFFER_COUNT][BLOCK_SIZE];
int bufferIndex = 0;

uint32_t noiseState = 0xA53C91E7;

// ---------------- VOICES ----------------

struct Voice {
  bool active;
  uint8_t type;
  float phase;
  float frequency;
  float amplitude;
  uint32_t age;
  uint32_t length;
};

Voice voices[VOICE_COUNT] = {};

// ---------------- RANDOM ----------------

uint32_t random32() {
  noiseState ^= noiseState << 13;
  noiseState ^= noiseState >> 17;
  noiseState ^= noiseState << 5;
  return noiseState;
}

float noiseSample() {
  return ((int32_t)(random32() & 65535) - 32768) / 32768.0f;
}

// ---------------- OSCILLATORS ----------------

float oscillator(float phase, int shape) {
  if (shape == 0)
    return phase < 0.5f ? 1.0f : -1.0f;

  if (shape == 1)
    return 1.0f - 4.0f * fabsf(phase - 0.5f);

  if (shape == 2)
    return 2.0f * phase - 1.0f;

  return sinf(phase * 6.2831853f);
}

// ---------------- VOICE CREATION ----------------

void addVoice(uint8_t type, float freq,
              float amp, uint32_t length) {
  int slot = -1;

  for (int i = 0; i < VOICE_COUNT; i++) {
    if (!voices[i].active) {
      slot = i;
      break;
    }
  }

  if (slot < 0) {
    slot = 0;
    for (int i = 1; i < VOICE_COUNT; i++) {
      if (voices[i].age > voices[slot].age)
        slot = i;
    }
  }

  voices[slot] = {
    true, type, 0.0f, freq, amp, 0, length
  };
}

// ---------------- SYNTHESIS ----------------

float renderVoice(Voice &v) {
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
      float freq = 42.0f + 145.0f * expf(-t * 13.0f);
      v.phase += freq / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;
      out = sinf(v.phase * 6.2831853f) * env * env;
      break;
    }

    case 1: { // SNARE
      v.phase += 190.0f / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;
      out = (noiseSample() * 0.8f +
             sinf(v.phase * 6.2831853f) * 0.2f) * env;
      break;
    }

    case 2: // CLOSED HAT
      out = noiseSample() * env * 0.65f;
      break;

    case 3: // OPEN HAT
      out = noiseSample() * env * 0.55f;
      break;

    case 4: { // CLAP
      float burst = (fmodf((float)v.age, 1050.0f) < 160.0f)
                    ? 1.0f : 0.18f;
      out = noiseSample() * env * burst;
      break;
    }

    case 5: { // TOM
      float freq = v.frequency * (1.0f - t * 0.55f);
      v.phase += freq / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;
      out = sinf(v.phase * 6.2831853f) * env;
      break;
    }

    case 6: // BASS
    case 7: { // LEAD
      v.phase += v.frequency / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;

      int shape = (v.type == 6) ? 0 : waveform;
      out = oscillator(v.phase, shape) * env;
      break;
    }

    case 8: { // GLITCH / NOISE
      float gate = (fmodf((float)v.age, 420.0f) < 180.0f)
                   ? 1.0f : -0.35f;
      out = noiseSample() * gate * env;
      break;
    }

    case 9: { // SCREAM
      float wobble = 1.0f + 0.035f * sinf(t * 190.0f);
      v.phase += (v.frequency * wobble) / SAMPLE_RATE;
      if (v.phase >= 1.0f) v.phase -= 1.0f;

      out = (oscillator(v.phase, 2) * 0.65f +
             oscillator(v.phase, 0) * 0.35f) * env;
      break;
    }
  }

  v.age++;
  return out * v.amplitude;
}

// ---------------- NOTE TABLES ----------------

const float bassNotes[16] = {
  65.41f, 65.41f, 77.78f, 98.00f,
  87.31f, 77.78f, 116.54f, 98.00f,
  65.41f, 77.78f, 87.31f, 98.00f,
  116.54f, 98.00f, 77.78f, 65.41f
};

const float leadNotes[16] = {
  261.63f, 311.13f, 392.00f, 466.16f,
  523.25f, 466.16f, 392.00f, 311.13f,
  622.25f, 523.25f, 466.16f, 392.00f,
  311.13f, 261.63f, 392.00f, 523.25f
};

// ---------------- STEP TRIGGER ----------------

void triggerStep(int step) {
  if (!muted[0] && pattern[0][step])
    addVoice(0, 55, 0.90f, 6500);

  if (!muted[1] && pattern[1][step])
    addVoice(1, 180, 0.55f, 5200);

  if (!muted[2] && pattern[2][step])
    addVoice(2, 9000, 0.23f, 1500);

  if (!muted[3] && pattern[3][step])
    addVoice(3, 7000, 0.28f, 6500);

  if (!muted[4] && pattern[4][step])
    addVoice(4, 1200, 0.42f, 4000);

  if (!muted[5] && pattern[5][step])
    addVoice(5, 145, 0.55f, 7000);

  if (!muted[6] && pattern[6][step])
    addVoice(6, bassNotes[step], 0.42f, 11000);

  if (!muted[7] && pattern[7][step])
    addVoice(7, leadNotes[step], 0.23f, 8500);

  if (!muted[8] && pattern[8][step])
    addVoice(8, 3000, 0.32f, 2800);

  if (!muted[9] && pattern[9][step])
    addVoice(9, leadNotes[step] * 0.5f, 0.30f, 10500);
}

// ---------------- DEMO PATTERN ----------------

void demoPattern() {
  memset(pattern, 0, sizeof(pattern));

  for (int i = 0; i < 16; i += 4)
    pattern[0][i] = true;

  pattern[0][7] = true;
  pattern[0][14] = true;

  pattern[1][4] = true;
  pattern[1][12] = true;
  pattern[1][15] = true;

  for (int i = 0; i < 16; i += 2)
    pattern[2][i] = true;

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

  pattern[8][6] = true;
  pattern[8][7] = true;
  pattern[8][14] = true;

  pattern[9][3] = true;
  pattern[9][7] = true;
  pattern[9][11] = true;
  pattern[9][15] = true;
}

// ---------------- AUDIO RENDER ----------------

void renderAudio(int16_t *buffer) {
  uint64_t samplesPerStep =
    ((uint64_t)SAMPLE_RATE * 60ULL) /
    ((uint64_t)bpm * 4ULL);

  for (int i = 0; i < BLOCK_SIZE; i++) {

    if (playing && sampleClock >= nextStepSample) {
      triggerStep(currentStep);
      currentStep = (currentStep + 1) % STEPS;
      nextStepSample += samplesPerStep;
    }

    float mix = 0.0f;

    for (int v = 0; v < VOICE_COUNT; v++) {
      if (voices[v].active)
        mix += renderVoice(voices[v]);
    }

    if (effects) {
      mix = tanhf(mix * 3.0f);
      mix = roundf(mix * 40.0f) / 40.0f;
    }

    mix *= 0.68f;

    if (mix > 1.0f) mix = 1.0f;
    if (mix < -1.0f) mix = -1.0f;

    buffer[i] = (int16_t)(mix * 32767.0f);
    sampleClock++;
  }
}

// ---------------- AUDIO SERVICE ----------------

void serviceAudio() {
  // Wait until the speaker queue has room.
  // Three rotating buffers avoid overwriting active audio.
  if (M5Cardputer.Speaker.isPlaying(0) < 2) {
    int16_t *buffer = audioBuffers[bufferIndex];

    renderAudio(buffer);

    bool queued = M5Cardputer.Speaker.playRaw(
      buffer,
      BLOCK_SIZE,
      SAMPLE_RATE,
      false,
      1,
      0,
      false
    );

    if (queued) {
      bufferIndex = (bufferIndex + 1) % BUFFER_COUNT;
    }
  }
}

// ---------------- CLEAR TRACK ----------------

void clearTrack() {
  for (int i = 0; i < STEPS; i++)
    pattern[selectedTrack][i] = false;
}

// ---------------- USER INPUT ----------------

void handleKey(char key) {
  if (key >= 'A' && key <= 'Z')
    key += 32;

  if (key == 'z' || key == ' ') {
    playing = !playing;

    if (playing) {
      currentStep = 0;
      nextStepSample = sampleClock;
    } else {
      for (int i = 0; i < VOICE_COUNT; i++)
        voices[i].active = false;
    }
    return;
  }

  // Select tracks 1-9 and 0 (track 10).
  if (key >= '1' && key <= '9') {
    selectedTrack = key - '1';
    return;
  }

  if (key == '0') {
    selectedTrack = 9;
    return;
  }

  if (key == '+' || key == '=') {
    if (bpm < 240) bpm += 5;
    return;
  }

  if (key == '-') {
    if (bpm > 60) bpm -= 5;
    return;
  }

  if (key == 'c') {
    clearTrack();
    return;
  }

  if (key == 'm') {
    muted[selectedTrack] = !muted[selectedTrack];
    return;
  }

  if (key == 'x') {
    effects = !effects;
    return;
  }

  if (key == 'v') {
    demoPattern();
    return;
  }

  if (key == 'n') {
    waveform = (waveform + 1) % 3;
    return;
  }

  for (int i = 0; i < STEPS; i++) {
    if (key == stepKeys[i]) {
      pattern[selectedTrack][i] =
        !pattern[selectedTrack][i];
      return;
    }
  }
}

// ---------------- DISPLAY ----------------

void drawUI() {
  auto &d = M5Cardputer.Display;

  int screenW = d.width();

  d.fillScreen(BG);
  d.setTextSize(1);

  d.setTextColor(CYAN, BG);
  d.drawString("ABYSS // CHIPSCREAM", 3, 3);

  d.setTextColor(YELLOW, BG);
  d.drawString(String(bpm) + " BPM", screenW - 49, 3);

  d.drawFastHLine(3, 15, screenW - 6, GREY);

  const int startX = 36;
  const int availableW = screenW - startX - 4;
  const int cellW = availableW / STEPS;

  for (int row = 0; row < TRACKS; row++) {
    int y = 19 + row * 10;

    uint16_t labelColor = WHITE;

    if (row == selectedTrack)
      labelColor = PINK;

    if (muted[row])
      labelColor = GREY;

    d.setTextColor(labelColor, BG);
    d.drawString(trackNames[row], 3, y);

    for (int col = 0; col < STEPS; col++) {
      int x = startX + col * cellW;
      int w = cellW - 2;

      uint16_t color = PANEL;

      if (pattern[row][col])
        color = (row < 6) ? CYAN : PINK;

      if (playing && col == currentStep)
        color = YELLOW;

      d.fillRect(x, y, w, 8, color);
      d.drawRect(x, y, w, 8, GREY);
    }
  }

  d.drawFastHLine(3, 122, screenW - 6, GREY);

  d.setTextColor(playing ? GREEN : RED, BG);
  d.drawString(playing ? "PLAY" : "STOP", 3, 125);

  d.setTextColor(effects ? CYAN : GREY, BG);
  d.drawString(effects ? "FX ON" : "FX OFF", 42, 125);

  d.setTextColor(WHITE, BG);
  d.drawString("Z PLAY  1-0 TRACK", 91, 125);
}

// ---------------- SETUP ----------------

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);

  // Horizontal landscape orientation.
  M5Cardputer.Display.setRotation(0);
  M5Cardputer.Display.setTextSize(1);
  M5Cardputer.Display.fillScreen(BG);

  M5Cardputer.Speaker.begin();
  M5Cardputer.Speaker.setVolume(160);

  memset(voices, 0, sizeof(voices));
  memset(muted, 0, sizeof(muted));

  demoPattern();
  drawUI();
}

// ---------------- MAIN LOOP ----------------

void loop() {
  M5Cardputer.update();

  if (M5Cardputer.Keyboard.isChange() &&
      M5Cardputer.Keyboard.isPressed()) {

    auto state = M5Cardputer.Keyboard.keysState();

    for (auto key : state.word) {
      handleKey(key);
    }
  }

  serviceAudio();

  static uint32_t lastDraw = 0;

  if (millis() - lastDraw >= 70) {
    drawUI();
    lastDraw = millis();
  }
}
