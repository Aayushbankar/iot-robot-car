// uno_motor_driver.ino — Arduino Uno: receives serial commands, drives L298N
// Pins: IN1=5, IN2=6, IN3=7, IN4=8, ENA=9 (PWM), ENB=10 (PWM)
// Protocol (newline-terminated):
//   FWD:80   REV:60   LEFT:70   RIGHT:70   STOP:0
//   Short form: F  B  L  R  S
// Replies: OK / ERR

const uint8_t IN1 = 5, IN2 = 6, IN3 = 7, IN4 = 8;
const uint8_t ENA = 9, ENB = 10;

uint8_t speedPct = 80;          // 0..100
unsigned long lastCmdMs = 0;
const unsigned long FAILSAFE_MS = 500;

void applyCmd(char cmd) {
  uint8_t duty = map(speedPct, 0, 100, 0, 255);
  switch (cmd) {
    case 'F':  // FWD
      digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
      digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
      break;
    case 'B':  // REV/BACK
      digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);
      digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);
      break;
    case 'L':  // LEFT pivot (left rev, right fwd)
      digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);
      digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
      break;
    case 'R':  // RIGHT pivot (left fwd, right rev)
      digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
      digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);
      break;
    default:   // STOP / 'S' / anything else
      digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
      digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
      duty = 0;
      break;
  }
  analogWrite(ENA, duty);
  analogWrite(ENB, duty);
  lastCmdMs = millis();
}

void parseAndExecute(String line) {
  line.trim();
  if (line.length() == 0) return;

  // Long form: "FWD:80", "REV:50", "LEFT:70", "RIGHT:70", "STOP:0"
  int colon = line.indexOf(':');
  if (colon >= 0) {
    String cmd = line.substring(0, colon);
    speedPct = constrain(line.substring(colon + 1).toInt(), 0, 100);
    if (cmd == "FWD") applyCmd('F');
    else if (cmd == "REV" || cmd == "BACK") applyCmd('B');
    else if (cmd == "LEFT") applyCmd('L');
    else if (cmd == "RIGHT") applyCmd('R');
    else applyCmd('S');
    Serial.println("OK");
    return;
  }

  // Short form: single char
  if (line.length() == 1) {
    char c = line[0];
    if (c == 'F' || c == 'B' || c == 'L' || c == 'R' || c == 'S') {
      applyCmd(c);
      Serial.println("OK");
    } else {
      Serial.println("ERR");
    }
    return;
  }

  Serial.println("ERR");
}

void setup() {
  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);
  pinMode(ENA, OUTPUT); pinMode(ENB, OUTPUT);

  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
  applyCmd('S');  // ensure stopped

  Serial.begin(115200);
  // Wait briefly for serial monitor to connect (optional)
  delay(500);
  Serial.println("UNO MOTOR DRIVER READY");
  Serial.println("Commands: FWD:80  REV:60  LEFT:70  RIGHT:70  STOP:0");
  Serial.println("Short:    F      B      L       R       S");
}

void loop() {
  // Failsafe: stop if no command for 500 ms
  if (millis() - lastCmdMs >= FAILSAFE_MS) {
    applyCmd('S');
  }

  // Read serial commands
  if (Serial.available()) {
    String line = Serial.readStringUntil('\n');
    parseAndExecute(line);
  }
}