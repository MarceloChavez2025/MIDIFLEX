// =============================================================================
// MIDI CONTROLLER PARA ARDUINO LEONARDO
// Versión Final (v9.5) - Añadido LED de Beat Sync (MIDI Clock)
// =============================================================================

// -----------------------------------------------------------------------------
// SECCIÓN 1: LIBRERÍAS
// -----------------------------------------------------------------------------
#include <MIDIUSB.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Encoder.h>

// -----------------------------------------------------------------------------
// SECCIÓN 2: CONFIGURACIÓN DE HARDWARE (PINES Y CONSTANTES)
// -----------------------------------------------------------------------------
#define ENCODER_PIN_A 5
#define ENCODER_PIN_B 6
#define ENCODER_BUTTON_PIN 4
#define BUTTON_1_PIN 7
#define BUTTON_2_PIN 8
#define BUTTON_3_PIN 9
#define BUTTON_4_PIN 10
#define MODE_BUTTON_PIN 11
#define FADER_PIN A0
#define POT_PIN A1
#define LCD_ADDRESS 0x27
#define LCD_COLS 16
#define LCD_ROWS 2

// --- NUEVO PIN PARA EL LED ---
#define LED_PIN 12 // Pin para el LED del beat

// -----------------------------------------------------------------------------
// SECCIÓN 3: ESTRUCTURAS DE DATOS Y ENUMERACIONES
// -----------------------------------------------------------------------------
struct Button {
  const uint8_t PIN;
  bool lastState;
  bool currentState;
};

enum ControlMode {
  MODE_NORMAL,
  MODE_TRANSPORT,
  MODE_PLUGIN,
  MODE_MIXER,
  TOTAL_MODES
};

// -----------------------------------------------------------------------------
// SECCIÓN 4: OBJETOS GLOBALES
// -----------------------------------------------------------------------------
LiquidCrystal_I2C lcd(LCD_ADDRESS, LCD_COLS, LCD_ROWS);
Encoder myEncoder(ENCODER_PIN_A, ENCODER_PIN_B);

Button buttons[] = {
  {ENCODER_BUTTON_PIN, HIGH, HIGH},
  {BUTTON_1_PIN, HIGH, HIGH},
  {BUTTON_2_PIN, HIGH, HIGH},
  {BUTTON_3_PIN, HIGH, HIGH},
  {BUTTON_4_PIN, HIGH, HIGH},
  {MODE_BUTTON_PIN, HIGH, HIGH}
};
const int encoderButton = 0;
const int button1 = 1;
const int button2 = 2;
const int button3 = 3;
const int button4 = 4;
const int modeButton = 5;

// -----------------------------------------------------------------------------
// SECCIÓN 5: VARIABLES GLOBALES DE ESTADO
// -----------------------------------------------------------------------------
ControlMode currentMode = MODE_NORMAL;
bool needsDisplayUpdate = true;
long encoderPosition = 0;
long lastEncoderPosition = 0;
bool showingTempMessage = false;
unsigned long tempMessageStartTime = 0;
const unsigned long tempMessageDuration = 1000;
String tempMessage = "";

// --- Estado Específico de Cada Modo ---
int normalSubMode = 0;
const int normalModeCCs[] = {23, 24, 25};
const char* normalModeNames[] = {"M-Vol", "M-Pan", "Cue-Vol"};
int normalModeValues[3] = {90, 64, 0};

const int TEMPO_DOWN_CC = 15;
const int TEMPO_UP_CC   = 16;
const int METRONOME_NOTE = 44;

int pluginParamIndex = 0;
const int pluginCCs[] = {30, 31, 32, 33, 34, 35, 36, 37};
const int totalPluginParams = sizeof(pluginCCs) / sizeof(pluginCCs[0]);
int pluginParamValues[totalPluginParams] = {0};
bool pluginBypassState = false;
const int BYPASS_CC = 90;
const int PRESET_PREV_CC = 94;
const int PRESET_NEXT_CC = 95;
const int PLUGIN_BTN3_CC = 96;

int mixerTrack = 0;
int mixerParamSubMode = 0;
const int mixerParamCCs[] = {10, 21, 22};
const char* mixerParamNames[] = {"Pan", "Snd A", "Snd B"};
const int totalMixerParams = 3;
bool trackMuteState = false;
bool trackSoloState = false;
bool trackArmState = false;
int lastFaderValue = -1;
int lastPotValue = -1;
const int TRACK_PREV_CC = 60;
const int TRACK_NEXT_CC = 61;

// --- NUEVAS VARIABLES: ESTADO DEL MIDI CLOCK (para LED) ---
byte clockTickCounter = 0;    // Contador de 0 a 23 (24 ticks por negra)
bool isPlaying = false;         // ¿Está el DAW en Play?
bool ledIsOn = false;           // ¿Está el LED encendido ahora mismo?
unsigned long ledFlashStartTime = 0; // Hora de inicio del flash
const int ledFlashDuration = 50;     // Duración del flash en ms (para que sea visible)

// -----------------------------------------------------------------------------
// SECCIÓN 6: DECLARACIÓN ANTICIPADA DE FUNCIONES (PROTOTIPOS)
// -----------------------------------------------------------------------------
void handleNormalMode();
void handleTransportMode();
void handlePluginMode();
void handleMixerMode();
void updateDisplay();
void readAllButtons();
bool wasJustPressed(int buttonIndex);
bool wasJustReleased(int buttonIndex);
void showTemporaryMessage(String msg);
void noteOn(byte ch, byte pitch, byte vel);
void noteOff(byte ch, byte pitch, byte vel);
void controlChange(byte ch, byte ctrl, byte val);
void programChange(byte ch, byte val);

void checkIncomingMidi(); // <-- NUEVA FUNCIÓN para leer el reloj

// =============================================================================
// ||                         CONFIGURACIÓN INICIAL                           ||
// =============================================================================
void setup() {
  for (int i = 0; i < sizeof(buttons) / sizeof(Button); i++) {
    pinMode(buttons[i].PIN, INPUT_PULLUP);
  }
  
  // --- NUEVO: Configurar el pin del LED ---
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW); // Asegurarse de que esté apagado al inicio

  lcd.init();
  lcd.backlight();
  lcd.clear();              // Limpia la pantalla
  lcd.setCursor(0, 0);      // Texto al inicio de la pantalla
  lcd.print("MIDIFLEX.V.0");    // Muestra tu mensaje
  delay(2000);              // Espera 2 segundos
  updateDisplay(); //Muestra la pantalla del modo normal despues de esperan 2 segundos
}

// =============================================================================
// ||                            BUCLE PRINCIPAL                              ||
// =============================================================================
void loop() {
  // --- NUEVO: Revisa si el DAW envió mensajes MIDI (como el reloj) ---
  checkIncomingMidi();

  // --- Lectura de Entradas ---
  readAllButtons();
  encoderPosition = myEncoder.read() / 4;

  // --- Cambio de Modo ---
  if (wasJustPressed(modeButton)) {
    currentMode = (ControlMode)((currentMode + 1) % TOTAL_MODES);
    lastEncoderPosition = encoderPosition;
    if (currentMode == MODE_PLUGIN) pluginParamIndex = 0;
    needsDisplayUpdate = true;
  }

  // --- Ejecutar Lógica del Modo Actual ---
  switch (currentMode) {
    case MODE_NORMAL:    handleNormalMode();    break;
    case MODE_TRANSPORT: handleTransportMode(); break;
    case MODE_PLUGIN:    handlePluginMode();    break;
    case MODE_MIXER:     handleMixerMode();     break;
  }

  // --- NUEVO: Lógica para apagar el LED después del flash ---
  if (ledIsOn && (millis() - ledFlashStartTime > ledFlashDuration)) {
    digitalWrite(LED_PIN, LOW);
    ledIsOn = false;
  }

  // --- Manejo de Mensajes Temporales ---
  if (showingTempMessage && (millis() - tempMessageStartTime > tempMessageDuration)) {
    showingTempMessage = false;
    needsDisplayUpdate = true;
  }

  // --- Actualización de Pantalla ---
  if (needsDisplayUpdate) {
    updateDisplay();
    needsDisplayUpdate = false;
  }

  // --- Envío de Datos MIDI ---
  MidiUSB.flush();
}

// =============================================================================
// ||                       MANEJO DE MODOS DE CONTROL                        ||
// =============================================================================
// (Todas las funciones handle...Mode() permanecen EXACTAMENTE IGUALES que antes)

// MODO 1: Global/Master y Pads
void handleNormalMode() {
  if (wasJustPressed(encoderButton)) {
    normalSubMode = (normalSubMode + 1) % 3;
    lastEncoderPosition = encoderPosition;
    needsDisplayUpdate = true;
  }
  if (encoderPosition != lastEncoderPosition) {
    normalModeValues[normalSubMode] += (encoderPosition > lastEncoderPosition) ? 1 : -1;
    normalModeValues[normalSubMode] = constrain(normalModeValues[normalSubMode], 0, 127);
    controlChange(0, normalModeCCs[normalSubMode], normalModeValues[normalSubMode]);
    lastEncoderPosition = encoderPosition;
    if (!showingTempMessage) { needsDisplayUpdate = true; }
  }
  if (wasJustPressed(button1)) { noteOn(9, 36, 127); showTemporaryMessage("--- PAD 1 ---"); }
  if (wasJustReleased(button1)) { noteOff(9, 36, 0); }
  if (wasJustPressed(button2)) { noteOn(9, 37, 127); showTemporaryMessage("--- PAD 2 ---"); }
  if (wasJustReleased(button2)) { noteOff(9, 37, 0); }
  if (wasJustPressed(button3)) { noteOn(9, 38, 127); showTemporaryMessage("--- PAD 3 ---"); }
  if (wasJustReleased(button3)) { noteOff(9, 38, 0); }
  if (wasJustPressed(button4)) { noteOn(9, 39, 127); showTemporaryMessage("--- PAD 4 ---"); }
  if (wasJustReleased(button4)) { noteOff(9, 39, 0); }
}

// MODO 2: Transporte (Con BPM Relativo y Metrónomo)
void handleTransportMode() {
  if (encoderPosition != lastEncoderPosition) {
    if (encoderPosition < lastEncoderPosition) {
      controlChange(0, TEMPO_DOWN_CC, 127);
    } else {
      controlChange(0, TEMPO_UP_CC, 127);
    }
    lastEncoderPosition = encoderPosition;
  }
  if (wasJustPressed(encoderButton)) {
    noteOn(0, METRONOME_NOTE, 127);
    showTemporaryMessage("METRONOMO");
  }
  if (wasJustPressed(button1)) { noteOn(0, 40, 127); showTemporaryMessage(">>> PLAY <<<"); }
  if (wasJustPressed(button2)) { noteOn(0, 41, 127); showTemporaryMessage("||| STOP |||"); }
  if (wasJustPressed(button3)) { noteOn(0, 42, 127); showTemporaryMessage("<<< REW  <<<"); }
  if (wasJustPressed(button4)) { noteOn(0, 43, 127); showTemporaryMessage(">>> FFW  >>>"); }
}

// MODO 3: PLUGIN (Presets ahora con CC 94 y 95)
void handlePluginMode() {
  if (wasJustPressed(encoderButton)) {
    pluginParamIndex = (pluginParamIndex + 1) % totalPluginParams;
    lastEncoderPosition = encoderPosition;
    needsDisplayUpdate = true;
  }
  if (wasJustPressed(button3)) {
    controlChange(0, PLUGIN_BTN3_CC, 127);
    showTemporaryMessage("FX (CC 96)");
    }
    //lastEncoderPosition = encoderPosition;
    //needsDisplayUpdate = true;
  
  if (encoderPosition != lastEncoderPosition) {
    pluginParamValues[pluginParamIndex] += (encoderPosition > lastEncoderPosition) ? 1 : -1;
    pluginParamValues[pluginParamIndex] = constrain(pluginParamValues[pluginParamIndex], 0, 127);
    controlChange(0, pluginCCs[pluginParamIndex], pluginParamValues[pluginParamIndex]);
    lastEncoderPosition = encoderPosition;
    if (!showingTempMessage) {
        needsDisplayUpdate = true;
    }
  }
  if (wasJustPressed(button1)) {
    controlChange(0, PRESET_PREV_CC, 127);
    showTemporaryMessage("Preset Ant.");
  }
  if (wasJustPressed(button2)) {
    controlChange(0, PRESET_NEXT_CC, 127);
    showTemporaryMessage("Preset Sig.");
  }
  if (wasJustPressed(button4)) {
    pluginBypassState = !pluginBypassState;
    controlChange(0, BYPASS_CC, pluginBypassState ? 127 : 0);
    needsDisplayUpdate = true;
  }
}

// MODO 4: Mezcla (Modo "Inteligente" - Selected Track)
void handleMixerMode() {
  analogRead(FADER_PIN); delay(1);
  int faderReading = analogRead(FADER_PIN);
  int faderValue = map(faderReading, 0, 1023, 0, 127);
  if (abs(faderValue - lastFaderValue) > 1) {
    controlChange(0, 7, faderValue);
    lastFaderValue = faderValue;
  }
  analogRead(POT_PIN); delay(1);
  int potReading = analogRead(POT_PIN);
  int potValue = map(potReading, 0, 1023, 0, 127);
  if (abs(potValue - lastPotValue) > 1) {
    controlChange(0, mixerParamCCs[mixerParamSubMode], potValue);
    lastPotValue = potValue;
  }
  if (encoderPosition != lastEncoderPosition) {
    if (encoderPosition < lastEncoderPosition) {
      controlChange(2, TRACK_PREV_CC, 127);
      if (mixerTrack > 0) mixerTrack--;
    } else {
      controlChange(2, TRACK_NEXT_CC, 127);
      if (mixerTrack < 15) mixerTrack++;
    }
    lastEncoderPosition = encoderPosition;
    needsDisplayUpdate = true;
  }
  if (wasJustPressed(encoderButton)) {
    mixerParamSubMode = (mixerParamSubMode + 1) % totalMixerParams;
    lastPotValue = -1;
    needsDisplayUpdate = true;
  }
  if (wasJustPressed(button1)) {
    trackMuteState = !trackMuteState;
    controlChange(0, 92, trackMuteState ? 127 : 0);
    needsDisplayUpdate = true;
  }
  if (wasJustPressed(button2)) {
    trackSoloState = !trackSoloState;
    controlChange(0, 91, trackSoloState ? 127 : 0);
    needsDisplayUpdate = true;
  }
  if (wasJustPressed(button3)) {
    trackArmState = !trackArmState;
    controlChange(0, 93, trackArmState ? 127 : 0);
    needsDisplayUpdate = true;
  }
  if (wasJustPressed(button4)) {
    noteOn(2, 50, 127);
    showTemporaryMessage("REC");
  }
}

// =============================================================================
// ||                          FUNCIONES DE UTILIDAD                          ||
// =============================================================================

// (updateDisplay, readAllButtons, wasJustPressed, wasJustReleased,
//  showTemporaryMessage, noteOn, noteOff, controlChange, programChange
//  permanecen EXACTAMENTE IGUALES que antes)

void updateDisplay() {
  lcd.clear();
  lcd.setCursor(0, 0);

  if (showingTempMessage) {
    if (currentMode == MODE_NORMAL) lcd.print("Normal");
    else if (currentMode == MODE_TRANSPORT) lcd.print("Transporte");
    else if (currentMode == MODE_PLUGIN) lcd.print("Plugin");
    else if (currentMode == MODE_MIXER) lcd.print("Mix");
    lcd.setCursor(0, 1);
    lcd.print(tempMessage);
  } else {
    switch (currentMode) {
      case MODE_NORMAL:
        lcd.print("Normal: "); lcd.print(normalModeNames[normalSubMode]);
        lcd.setCursor(0, 1);
        lcd.print("CC "); lcd.print(normalModeCCs[normalSubMode]);
        lcd.print(" Val: "); lcd.print(normalModeValues[normalSubMode]);
        break;
      case MODE_TRANSPORT:
        lcd.print("Transporte:");
        lcd.setCursor(0, 1);
        lcd.print("Enc: Tempo/Metro");
        break;
      case MODE_PLUGIN:
        lcd.print("Plugin:");
        lcd.print(pluginBypassState ? " [Bypass]" : "");
        lcd.setCursor(0, 1);
        lcd.print("Prm:"); lcd.print(pluginParamIndex + 1);
        lcd.print(" Val:"); lcd.print(pluginParamValues[pluginParamIndex]);
        break;
      case MODE_MIXER:
        lcd.print("Mix:");
        if (mixerTrack + 1 < 10) lcd.print(" ");
        lcd.print(mixerTrack + 1);
        lcd.print(" Pt:"); lcd.print(mixerParamNames[mixerParamSubMode]);
        lcd.setCursor(0, 1);
        lcd.print("M["); lcd.print(trackMuteState ? "X" : " "); lcd.print("] ");
        lcd.print("S["); lcd.print(trackSoloState ? "X" : " "); lcd.print("] ");
        lcd.print("R["); lcd.print(trackArmState ? "X" : " "); lcd.print("]");
        break;
    }
  }
}

void readAllButtons() {
  for (int i = 0; i < sizeof(buttons) / sizeof(Button); i++) {
    buttons[i].lastState = buttons[i].currentState;
    buttons[i].currentState = digitalRead(buttons[i].PIN);
  }
}

bool wasJustPressed(int buttonIndex) {
  return (buttons[buttonIndex].lastState == HIGH && buttons[buttonIndex].currentState == LOW);
}

bool wasJustReleased(int buttonIndex) {
  return (buttons[buttonIndex].lastState == LOW && buttons[buttonIndex].currentState == HIGH);
}

void showTemporaryMessage(String msg) {
  tempMessage = msg;
  tempMessageStartTime = millis();
  showingTempMessage = true;
  needsDisplayUpdate = true;
}

void noteOn(byte ch, byte pitch, byte vel) { midiEventPacket_t p = {0x9, 0x90 | ch, pitch, vel}; MidiUSB.sendMIDI(p); }
void noteOff(byte ch, byte pitch, byte vel) { midiEventPacket_t p = {0x8, 0x80 | ch, pitch, vel}; MidiUSB.sendMIDI(p); }
void controlChange(byte ch, byte ctrl, byte val) { midiEventPacket_t p = {0xB, 0xB0 | ch, ctrl, val}; MidiUSB.sendMIDI(p); }
void programChange(byte ch, byte val) { midiEventPacket_t p = {0xC, 0xC0 | ch, val}; MidiUSB.sendMIDI(p); }


// =============================================================================
// ||                NUEVA FUNCIÓN: LECTURA DE MIDI ENTRANTE (CLOCK)          ||
// =============================================================================
void checkIncomingMidi() {
  midiEventPacket_t rx; // Paquete para recibir datos
  
  do {
    rx = MidiUSB.read(); // Lee un paquete MIDI
    if (rx.header != 0) { // Si el paquete no está vacío...
      
      // Extrae el byte de estado (el tipo de mensaje)
      // Para mensajes de reloj, el tipo está en el primer byte.
      byte statusByte = rx.byte1;

      // --- Lógica del MIDI Clock ---
      switch (statusByte) {
        case 0xFA: // Mensaje "Start"
          isPlaying = true;
          clockTickCounter = 0; // Resetea el contador al empezar
          break;
          
        case 0xFC: // Mensaje "Stop"
          isPlaying = false;
          clockTickCounter = 0;
          digitalWrite(LED_PIN, LOW); // Apaga el LED
          ledIsOn = false;
          break;
          
        case 0xF8: // Mensaje "Timing Clock" (el "tick" del tempo)
          if (isPlaying) {
            clockTickCounter++; // Incrementa el tick
            
            // 24 ticks = 1 negra (un beat)
            if (clockTickCounter >= 24) {
              clockTickCounter = 0; // Resetea el contador
              
              // ¡Es el BEAT! Enciende el LED y registra la hora
              digitalWrite(LED_PIN, HIGH);
              ledIsOn = true;
              ledFlashStartTime = millis();
            }
          }
          break;
      }
    }
  } while (rx.header != 0); // Sigue leyendo mientras haya mensajes en la cola
}