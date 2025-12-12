// ===== Pin assignments =====
// Valve 1 (Region 1)
// IMPORTANT: For Valve 1, the physical direction pins are reversed:
// - Pulsing this pin physically OPENS Valve 1:
const int V1_OPEN_PIN_PHYS  = 4; // L298N IN2 -> OUT2 -> Valve1 Yellow (for example)
// - Pulsing this pin physically CLOSES Valve 1:
const int V1_CLOSE_PIN_PHYS = 3; // L298N IN1 -> OUT1 -> Valve1 Red

// Valve 2 (Region 2) – normal mapping:
// Pulsing V2_OPEN_PIN_PHYS opens Valve 2, V2_CLOSE_PIN_PHYS closes it.
const int V2_OPEN_PIN_PHYS  = 6; // L298N IN3 -> OUT3 -> Valve2 Red
const int V2_CLOSE_PIN_PHYS = 7; // L298N IN4 -> OUT4 -> Valve2 Yellow

// ===== Timing model =====
// 100% open = 60 degrees of rotation (flow saturates by ~60°)
// Valve 1: 90° in 4.2 s -> 60° in 2.8 s -> 2800 ms for 0 -> 100%
// Valve 2: 90° in 4.7 s -> 60° in ~3.13 s -> 3130 ms for 0 -> 100%

const float V1_MS_PER_PERCENT = 2800.0 / 100.0;  // 28.0 ms per %
const float V2_MS_PER_PERCENT = 3130.0 / 100.0;  // 31.3 ms per %

const unsigned long FULL_TRAVEL_MARGIN_MS = 1000; // +1 s margin to ensure full open/close

// Current state (software belief), 0–100 %
int valve1Percent = 0;
int valve2Percent = 0;

void setup() {
  Serial.begin(9600);

  pinMode(V1_OPEN_PIN_PHYS,  OUTPUT);
  pinMode(V1_CLOSE_PIN_PHYS, OUTPUT);
  pinMode(V2_OPEN_PIN_PHYS,  OUTPUT);
  pinMode(V2_CLOSE_PIN_PHYS, OUTPUT);

  digitalWrite(V1_OPEN_PIN_PHYS,  LOW);
  digitalWrite(V1_CLOSE_PIN_PHYS, LOW);
  digitalWrite(V2_OPEN_PIN_PHYS,  LOW);
  digitalWrite(V2_CLOSE_PIN_PHYS, LOW);

  delay(2000); // startup buffer

  // Initialize both valves to 0% (fully closed) from an unknown position.
  // We treat this as "fromUnknown = true" to force full-travel + margin.
  driveValveToPercent(1, 0, true);
  driveValveToPercent(2, 0, true);
}

// Pulse a physical direction pin for a given duration
void pulsePin(int pin, unsigned long durationMs) {
  if (durationMs == 0) return;
  digitalWrite(pin, HIGH);
  delay(durationMs);
  digitalWrite(pin, LOW);
}

// Drive a valve to a target percentage [0,100]
// valveId: 1 or 2
// fromUnknown: if true, we assume the current mechanical position is not trustworthy
//   and allow extra motion even if the software state says we're already there.
void driveValveToPercent(int valveId, int targetPercent, bool fromUnknown) {
  targetPercent = constrain(targetPercent, 0, 100);

  int currentPercent;
  float msPerPercent;
  int openPin, closePin;

  if (valveId == 1) {
    currentPercent = valve1Percent;
    msPerPercent   = V1_MS_PER_PERCENT;
    openPin        = V1_OPEN_PIN_PHYS;   // already mapped to "physical open"
    closePin       = V1_CLOSE_PIN_PHYS;  // "physical close"
  } else {
    currentPercent = valve2Percent;
    msPerPercent   = V2_MS_PER_PERCENT;
    openPin        = V2_OPEN_PIN_PHYS;
    closePin       = V2_CLOSE_PIN_PHYS;
  }

  int delta = targetPercent - currentPercent;

  // If target == current and not fromUnknown, nothing to do
  if (delta == 0 && !fromUnknown) {
    return;
  }

  int directionPin;
  int moveMagnitudePercent;

  if (delta > 0) {
    // Need to OPEN
    directionPin = openPin;
    moveMagnitudePercent = delta;
  } else if (delta < 0) {
    // Need to CLOSE
    directionPin = closePin;
    moveMagnitudePercent = -delta;
  } else {
    // delta == 0 but fromUnknown == true:
    // perform a full closing sweep to guarantee closure
    directionPin = closePin;
    moveMagnitudePercent = 100;
  }

  // Base pulse duration based on needed percent change
  unsigned long durationMs = (unsigned long)(moveMagnitudePercent * msPerPercent);

  // If going to 0% or 100% (or fromUnknown), add extra 1 s margin
  if (targetPercent == 0 || targetPercent == 100 || fromUnknown) {
    durationMs += FULL_TRAVEL_MARGIN_MS;
  }

  Serial.print("Valve ");
  Serial.print(valveId);
  Serial.print(": ");
  Serial.print(currentPercent);
  Serial.print("% -> ");
  Serial.print(targetPercent);
  Serial.print("%, pulse ");
  Serial.print(durationMs);
  Serial.println(" ms");

  pulsePin(directionPin, durationMs);

  // Update software belief of position
  if (valveId == 1) {
    valve1Percent = targetPercent;
  } else {
    valve2Percent = targetPercent;
  }
}

void loop() {
  // Expect lines like "30,70" from Python (Valve1%,Valve2%)
  if (Serial.available()) {
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) return;

    int commaIdx = line.indexOf(',');
    if (commaIdx == -1) {
      Serial.print("Bad input: ");
      Serial.println(line);
      return;
    }

    String s1 = line.substring(0, commaIdx);
    String s2 = line.substring(commaIdx + 1);

    // Logical percentages from AI (0–100)
    int logical1 = s1.toInt();
    int logical2 = s2.toInt();

    logical1 = constrain(logical1, 0, 100);
    logical2 = constrain(logical2, 0, 100);

    // === Empirical scaling ===
    // Equal-flow observed at physical V1=40, V2=60 when logically "equal" (50/50).
    // Use:
    //   P1 = 0.8 * L1   (so 50 -> 40)
    //   P2 = 1.2 * L2   (so 50 -> 60, clipped at 100)
    int phys1 = (int)round(logical1 * 0.8);
    int phys2 = (int)round(logical2 * 1.2);

    phys1 = constrain(phys1, 0, 100);
    phys2 = constrain(phys2, 0, 100);

    Serial.print("Received logical targets: V1=");
    Serial.print(logical1);
    Serial.print("%, V2=");
    Serial.print(logical2);
    Serial.println("%");

    Serial.print("Mapped physical targets: V1=");
    Serial.print(phys1);
    Serial.print("%, V2=");
    Serial.print(phys2);
    Serial.println("%");

    // Drive valves to physical targets (fromUnknown=false in normal operation)
    driveValveToPercent(1, phys1, false);
    driveValveToPercent(2, phys2, false);
  }
}
