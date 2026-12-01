
#include <M5Cardputer.h>

// ABYSS.DRUM.exe
// Secuenciador de 16 pasos para M5Stack Cardputer ADV

#define TRACKS 6
#define STEPS 16

const char* trackNames[TRACKS] = {
  "KICK", "SNARE", "HAT", "OPEN", "CLAP", "TOM"
};

// Colores RGB565
const uint16_t BG      = 0x0841;
const uint16_t COL_WHITE  = 0xFFFF;
const uint16_t COL_GREEN  = 0x07E0;
const uint16_t COL_CYAN   = 0x07FF;
const uint16_t COL_YELLOW = 0xFFE0;
const uint16_t COL_RED    = 0xF800;
const uint16_t COL_GREY   = 0x7BEF;
const uint16_t COL_DARK   = 0x2104;

bool pattern[TRACKS][STEPS] = {};
bool playing = false;

int bpm = 120;
int currentStep = 0;
int selectedTrack = 0;

unsigned long lastTick = 0;
unsigned long stepInterval() {
  return 60000UL / (bpm * 4);
}

const char stepKeys[] = "qwertyuiopasdfgh";

void drawInterface() {
  auto &display = M5Cardputer.Display;

  display.fillScreen(BG);

  display.setTextSize(1);
  display.setTextColor(CYAN, BG);
  display.setCursor(3, 3);
  display.print("ABYSS.DRUM.exe");

  display.setTextColor(WHITE, BG);
  display.setCursor(158, 3);
  display.printf("%d BPM", bpm);

  display.drawFastHLine(2, 17, 236, GREY);

  for (int row = 0; row < TRACKS; row++) {
    int y = 24 + row * 15;

    display.setTextColor(
      row == selectedTrack ? YELLOW : WHITE, BG
    );
    display.setCursor(3, y + 3);
    display.print(trackNames[row]);

    for (int col = 0; col < STEPS; col++) {
      int x = 43 + col * 11;
      bool active = pattern[row][col];

      uint16_t color = active ? GREEN : DARK;

      if (col % 4 == 0 && !active) {
        color = GREY;
      }

      display.fillRect(x, y, 9, 11, color);

      if (playing && col == currentStep) {
        display.drawRect(x - 1, y - 1, 11, 13, YELLOW);
      }
    }
  }

  display.drawFastHLine(2, 116, 236, GREY);

  display.setTextColor(GREEN, BG);
  display.setCursor(3, 120);
  display.print(playing ? "PLAY" : "STOP");

  display.setTextColor(WHITE, BG);
  display.setCursor(43, 120);
  display.print("Z:PLAY  +/-:BPM  1-6:TRACK");
}

void setDefaultPattern() {
  // Kick
  pattern[0][0] = true;
  pattern[0][8] = true;

  // Snare
  pattern[1][4] = true;
  pattern[1][12] = true;

  // Hi-hat
  for (int i = 0; i < STEPS; i += 2) {
    pattern[2][i] = true;
  }

  // Open hat
  pattern[3][7] = true;
  pattern[3][15] = true;

  // Clap
  pattern[4][4] = true;
  pattern[4][12] = true;

  // Tom
  pattern[5][10] = true;
}

void playStepSound(int step) {
  // El altavoz reproduce un tono por paso.
  // Si hay varios golpes simultáneos, se prioriza
  // el primero según el orden de las pistas.

  const int frequencies[TRACKS] = {
    95,    // Kick
    210,   // Snare
    6500,  // Hi-hat
    8500,  // Open hat
    1200,  // Clap
    150    // Tom
  };

  const int durations[TRACKS] = {
    65, 35, 12, 45, 25, 55
  };

  for (int track = 0; track < TRACKS; track++) {
    if (pattern[track][step]) {
      M5Cardputer.Speaker.tone(
        frequencies[track],
        durations[track]
      );
      break;
    }
  }
}

void advanceSequencer() {
  unsigned long now = millis();

  if (playing && now - lastTick >= stepInterval()) {
    lastTick = now;

    playStepSound(currentStep);

    currentStep = (currentStep + 1) % STEPS;
    drawInterface();
  }
}

void handleKey(char key) {
  key = tolower(key);

  if (key == 'z') {
    playing = !playing;
    lastTick = millis();
    drawInterface();
    return;
  }

  if (key == '+' || key == '=') {
    bpm = min(240, bpm + 5);
    drawInterface();
    return;
  }

  if (key == '-') {
    bpm = max(40, bpm - 5);
    drawInterface();
    return;
  }

  if (key >= '1' && key <= '6') {
    selectedTrack = key - '1';
    drawInterface();
    return;
  }

  if (key == 'c') {
    for (int i = 0; i < STEPS; i++) {
      pattern[selectedTrack][i] = false;
    }
    drawInterface();
    return;
  }

  if (key == ' ') {
    playing = !playing;
    lastTick = millis();
    drawInterface();
    return;
  }

  for (int i = 0; i < STEPS; i++) {
    if (key == stepKeys[i]) {
      pattern[selectedTrack][i] =
        !pattern[selectedTrack][i];

      drawInterface();
      return;
    }
  }
}

void setup() {
  auto cfg = M5.config();

  M5Cardputer.begin(cfg, true);

  M5Cardputer.Display.setRotation(1);
  M5Cardputer.Display.setTextSize(1);

  M5Cardputer.Speaker.setVolume(180);

  setDefaultPattern();
  drawInterface();
}

void loop() {
  M5Cardputer.update();

  if (M5Cardputer.Keyboard.isChange() &&
      M5Cardputer.Keyboard.isPressed()) {

    auto keys = M5Cardputer.Keyboard.keysState();

    for (char key : keys.word) {
      handleKey(key);
    }
  }

  advanceSequencer();
}
