// NEC command sweep for a fireplace (no IR receiver needed)
// Library: IRremoteESP8266 (Arduino Library Manager)
//
// Wiring: same IR LED on GPIO4 as fireplace_ir.ino.
// With the direct 100-ohm hookup, hold the LED within ~30 cm of the fireplace's
// IR window (usually next to the LED display / control buttons).
//
// Serial Monitor @ 115200, line ending "Newline". Commands:
//   go        start / resume the sweep
//   p         pause (do this the moment the fireplace reacts)
//   r         resend the current command
//   n / b     send next / previous command
//   c 1A      jump to command 0x1A (hex) and send it
//   a 00      set NEC address (hex), resets to command 0x00
//   i 1500    milliseconds between codes while sweeping
//
// When the display changes or it beeps, type p, then use b / r to confirm which
// command did it (the reaction can lag one code behind). Write down each hit.

#include <Arduino.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>

const uint16_t IR_SEND_PIN = 4;
IRsend irsend(IR_SEND_PIN);

uint16_t address = 0x00;
int cmd = 0;               // current command 0-255
bool running = false;
uint32_t intervalMs = 1500;
uint32_t lastSend = 0;
String line;

void sendCmd(int c) {
  uint32_t code = irsend.encodeNEC(address, (uint16_t)c);
  irsend.sendNEC(code, 32, 0);   // no repeat frames (a "held" button can trigger other functions)
  Serial.printf("addr 0x%02X  cmd 0x%02X (%3d)  NEC 0x%08lX\n",
                address, c, c, (unsigned long)code);
}

void handleLine(String s) {
  s.trim();
  if (s.length() == 0) return;
  String arg = s.length() > 2 ? s.substring(2) : "";
  arg.trim();

  if (s == "go")      { running = true;  Serial.println(">> sweeping"); }
  else if (s == "p")  { running = false; Serial.printf(">> paused at cmd 0x%02X\n", cmd); }
  else if (s == "r")  { sendCmd(cmd); }
    else if (s == "t")  { for (int k = 0; k < 40; k++) sendCmd(cmd); Serial.println(">> test burst done"); }
  else if (s == "n")  { if (cmd < 255) cmd++; sendCmd(cmd); }
  else if (s == "b")  { if (cmd > 0) cmd--;   sendCmd(cmd); }
  else if (s.startsWith("c ")) { cmd = constrain((int)strtol(arg.c_str(), nullptr, 16), 0, 255); sendCmd(cmd); }
  else if (s.startsWith("a ")) { address = strtol(arg.c_str(), nullptr, 16) & 0xFFFF; cmd = 0; running = false;
                                  Serial.printf(">> address 0x%02X, cmd reset to 0x00 (type go)\n", address); }
  else if (s.startsWith("i ")) { intervalMs = max(200L, arg.toInt()); Serial.printf(">> interval %lu ms\n", (unsigned long)intervalMs); }
  else Serial.println("?? commands: go p r n b c<hex> a<hex> i<ms>");
}

void setup() {
  Serial.begin(115200);
  irsend.begin();
  delay(500);
  Serial.println("\nNEC sweep ready. Address 0x00. Type 'go' to start.");
}

void loop() {
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { handleLine(line); line = ""; }
    else line += ch;
  }

  if (running && millis() - lastSend >= intervalMs) {
    lastSend = millis();
    sendCmd(cmd);
    if (cmd >= 255) {
      running = false;
      Serial.printf(">> finished address 0x%02X. Try another: a 80, a 01, a FF, then go\n", address);
    } else {
      cmd++;
    }
  }
}
