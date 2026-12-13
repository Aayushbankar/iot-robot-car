// rc_car_wifi_ws — 4-way tank control + PWM speed, LOW-LAG link
// Based on rc_car_wifi (LEDGER section 7) with the lag fixes:
//   1. Persistent WebSocket (port 81) replaces per-command HTTP requests:
//      no TCP/HTTP handshake per taps — a press is one tiny frame.
//   2. WiFi.setSleep(false): ESP8266 modem-sleep was adding 100 ms..1.6 s
//      of random wake-up delay (baseline ping: 53% loss, avg 714 ms).
//   3. WS disconnect = instant STOP (in addition to the 500 ms failsafe).
//   4. Heartbeat while held drops to 100 ms (cheap now: no new connection).
// HTTP :80 still serves the page and keeps /drive as a fallback (pagehide beacon).
// Network: set WIFI_SSID / WIFI_PASS below to your 2.4 GHz WPA2 hotspot.
// Real credentials are kept out of this public repo (LEDGER section 9).
//
// WIRING (ENA/ENB shunts REMOVED, ultrasonic disconnected from D1/D2):
//   NodeMCU D1 (GPIO5)  -> L298N ENA   (left PWM speed)
//   NodeMCU D2 (GPIO4)  -> L298N ENB   (right PWM speed)
//   NodeMCU D5 (GPIO14) -> L298N IN1   (left)
//   NodeMCU D6 (GPIO12) -> L298N IN2   (left)
//   NodeMCU D7 (GPIO13) -> L298N IN3   (right)
//   NodeMCU D8 (GPIO15) -> L298N IN4   (right)
//   Common GND NodeMCU <-> L298N is REQUIRED.
// LED: blink = joining Wi-Fi, ON = driving, OFF = connected & idle.

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <WebSocketsServer.h>

const char *WIFI_SSID = "YOUR_SSID";
const char *WIFI_PASS = "YOUR_PASSWORD";
const char *MDNS_HOST = "nodemcu";  // http://nodemcu.local

const uint8_t IN1_PIN = 14;  // D5 -> L298N IN1 (left)
const uint8_t IN2_PIN = 12;  // D6 -> L298N IN2 (left)
const uint8_t IN3_PIN = 13;  // D7 -> L298N IN3 (right)
const uint8_t IN4_PIN = 15;  // D8 -> L298N IN4 (right)
const uint8_t ENA_PIN = 5;   // D1 -> L298N ENA (left PWM speed)
const uint8_t ENB_PIN = 4;   // D2 -> L298N ENB (right PWM speed)

const unsigned long FAILSAFE_MS = 500;
const unsigned long BLINK_MS = 300;

unsigned long lastCmdMs = 0;
unsigned long lastBlinkMs = 0;
bool ledPhase = false;
bool wifiWasDown = true;
bool mdnsUp = false;
bool wsBegun = false;

uint8_t lastCmd = 0;      // 0=STOP 1=FWD 2=BACK/REV 3=LEFT 4=RIGHT
uint8_t speedPct = 80;    // 0..100, from web slider

ESP8266WebServer server(80);
WebSocketsServer wsServer(81);

void applyCmd(uint8_t cmd) {
  uint16_t duty = (uint16_t)(((uint32_t)speedPct * 255UL) / 100UL);
  switch (cmd) {
    case 1:  // FWD
      digitalWrite(IN1_PIN, HIGH); digitalWrite(IN2_PIN, LOW);
      digitalWrite(IN3_PIN, HIGH); digitalWrite(IN4_PIN, LOW);
      break;
    case 2:  // BACK/REV
      digitalWrite(IN1_PIN, LOW);  digitalWrite(IN2_PIN, HIGH);
      digitalWrite(IN3_PIN, LOW);  digitalWrite(IN4_PIN, HIGH);
      break;
    case 3:  // LEFT pivot: left rev, right fwd
      digitalWrite(IN1_PIN, LOW);  digitalWrite(IN2_PIN, HIGH);
      digitalWrite(IN3_PIN, HIGH); digitalWrite(IN4_PIN, LOW);
      break;
    case 4:  // RIGHT pivot: left fwd, right rev
      digitalWrite(IN1_PIN, HIGH); digitalWrite(IN2_PIN, LOW);
      digitalWrite(IN3_PIN, LOW);  digitalWrite(IN4_PIN, HIGH);
      break;
    default:  // STOP
      digitalWrite(IN1_PIN, LOW); digitalWrite(IN2_PIN, LOW);
      digitalWrite(IN3_PIN, LOW); digitalWrite(IN4_PIN, LOW);
      duty = 0;
      break;
  }
  analogWrite(ENA_PIN, duty);
  analogWrite(ENB_PIN, duty);
  lastCmd = cmd;
}

uint8_t cmdFromString(const String &c) {
  if (c == "FWD") return 1;
  if (c == "BACK" || c == "REV") return 2;
  if (c == "LEFT") return 3;
  if (c == "RIGHT") return 4;
  return 0;
}

void setSpeedFromLong(long s) {
  if (s < 0) s = 0;
  if (s > 100) s = 100;
  speedPct = (uint8_t)s;
}

// WS message format: "FWD:80" / "BACK:80" / "LEFT:80" / "RIGHT:80" / "STOP:0" / "PING"
void onWsEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case WStype_DISCONNECTED:
      applyCmd(0);  // link gone -> stop now, don't wait for failsafe
      break;
    case WStype_CONNECTED:
      break;
    case WStype_TEXT: {
      String msg;
      msg.reserve(length + 1);
      for (size_t i = 0; i < length; i++) msg += (char)payload[i];
      int colon = msg.indexOf(':');
      String c = (colon >= 0) ? msg.substring(0, colon) : msg;
      if (c == "PING") {  // latency probe only — must NOT refresh the failsafe
        wsServer.sendTXT(num, "PONG", 4);
        break;
      }
      if (colon >= 0) setSpeedFromLong(msg.substring(colon + 1).toInt());
      applyCmd(cmdFromString(c));
      lastCmdMs = millis();
      break;
    }
    default:
      break;
  }
}

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>RC Car</title>
<style>
html,body{margin:0;height:100%;background:#111;color:#eee;font-family:system-ui,sans-serif;
  display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14px;user-select:none;-webkit-user-select:none;touch-action:none}
h1{font-size:20px;margin:0;letter-spacing:2px}
#st{font-size:15px;color:#f66;font-weight:700}
.grid{display:grid;grid-template-columns:repeat(3,96px);grid-template-rows:repeat(3,96px);gap:10px}
button{font-size:22px;font-weight:700;border:0;border-radius:14px;background:#2a2a2e;color:#eee;touch-action:none}
button:active{background:#3d7cff}
.wide{grid-column:2}
.spdWrap{display:flex;align-items:center;gap:10px;font-size:15px}
#spd{width:min(62vw,340px)}
#spdVal{min-width:52px;text-align:left;color:#8f8;font-weight:700}
</style></head><body>
<h1>RC CAR</h1><div id="st">CONNECTING…</div>
<div class="grid">
  <div></div><button data-c="FWD" class="wide">&#9650;</button><div></div>
  <button data-c="LEFT">&#9664;</button>
  <button data-c="STOP" id="stopBtn">&#9632;</button>
  <button data-c="RIGHT">&#9654;</button>
  <div></div><button data-c="BACK" class="wide">&#9660;</button><div></div>
</div>
<div class="spdWrap"><label for="spd">SPEED</label>
<input id="spd" type="range" min="25" max="100" value="80"><span id="spdVal">80%</span></div>
<script>
let ws=null,timer=null,cur=null,pingAt=0,lat=null,reconnectT=null;
const st=document.getElementById('st');
const spd=document.getElementById('spd');
const spdVal=document.getElementById('spdVal');
function speed(){return parseInt(spd.value,10);}
function show(){
  const link=(ws&&ws.readyState===1)?'LINK':'NO LINK';
  st.textContent=(cur||'STOP')+' · '+link+(lat!=null?' · '+lat+' ms':'');
  st.style.color=(link==='LINK')?'#8f8':'#f66';
}
function up(){return ws&&ws.readyState===1;}
function send(c){
  cur=c;
  if(up()){try{ws.send(c+':'+speed());}catch(e){}}
  else{fetch('/drive?c='+c+'&s='+speed()).catch(()=>{});}
  show();
}
function press(c){
  if(timer){clearInterval(timer);timer=null;}
  send(c);
  if(c!=='STOP')timer=setInterval(()=>{if(cur)send(cur);},100);
}
function release(){
  if(timer){clearInterval(timer);timer=null;}
  send('STOP');
}
function connect(){
  try{ws=new WebSocket('ws://'+location.hostname+':81');}catch(e){show();return;}
  ws.onopen=()=>{show();if(cur&&cur!=='STOP')send(cur);};
  ws.onclose=()=>{show();clearTimeout(reconnectT);reconnectT=setTimeout(connect,300);};
  ws.onerror=()=>{try{ws.close();}catch(e){}};
  ws.onmessage=e=>{if(e.data==='PONG'){lat=Date.now()-pingAt;show();}};
  show();
}
connect();
setInterval(()=>{if(up()){pingAt=Date.now();try{ws.send('PING');}catch(e){}}},1000);
spd.addEventListener('input',()=>{
  spdVal.textContent=speed()+'%';
  if(cur&&cur!=='STOP')send(cur);
});
document.querySelectorAll('button[data-c]').forEach(b=>{
  b.addEventListener('pointerdown',e=>{e.preventDefault();press(b.dataset.c);});
  b.addEventListener('pointerup',release);
  b.addEventListener('pointerleave',()=>{if(timer)release();});
  b.addEventListener('pointercancel',release);
  b.addEventListener('contextmenu',e=>e.preventDefault());
});
document.addEventListener('visibilitychange',()=>{if(document.hidden)release();});
window.addEventListener('pagehide',()=>{release();try{navigator.sendBeacon('/drive?c=STOP&s=0');}catch(e){}});
</script></body></html>
)rawliteral";

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

// HTTP fallback (used if WS is down, and by the pagehide beacon)
void handleDrive() {
  if (!server.hasArg("c")) { server.send(400); return; }
  if (server.hasArg("s")) setSpeedFromLong(server.arg("s").toInt());
  applyCmd(cmdFromString(server.arg("c")));
  lastCmdMs = millis();
  server.send(200, "text/plain", "ok");
}

void setup() {
  Serial.begin(115200);
  pinMode(IN1_PIN, OUTPUT);
  pinMode(IN2_PIN, OUTPUT);
  pinMode(IN3_PIN, OUTPUT);
  pinMode(IN4_PIN, OUTPUT);
  pinMode(ENA_PIN, OUTPUT);
  pinMode(ENB_PIN, OUTPUT);
  analogWriteRange(255);
  analogWrite(ENA_PIN, 0);
  analogWrite(ENB_PIN, 0);
  applyCmd(0);

  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  WiFi.setSleep(false);  // key lag fix: no modem-sleep wake-up delays
  Serial.print("Connecting to ");
  Serial.println(WIFI_SSID);

  wsServer.onEvent(onWsEvent);

  server.on("/", handleRoot);
  server.on("/drive", handleDrive);
  server.begin();
}

void loop() {
  unsigned long now = millis();

  if (lastCmd != 0 && now - lastCmdMs >= FAILSAFE_MS) {
    applyCmd(0);
    Serial.println("FAILSAFE STOP (no command in 500 ms)");
  }

  bool connected = (WiFi.status() == WL_CONNECTED);

  if (!connected) {
    wifiWasDown = true;
    mdnsUp = false;
    if (now - lastBlinkMs >= BLINK_MS) {
      lastBlinkMs = now;
      ledPhase = !ledPhase;
      digitalWrite(LED_BUILTIN, ledPhase ? LOW : HIGH);
    }
    return;  // failsafe above still runs
  }

  if (wifiWasDown) {
    wifiWasDown = false;
    Serial.print("WiFi OK  IP: ");
    Serial.print(WiFi.localIP());
    if (MDNS.begin(MDNS_HOST)) {
      mdnsUp = true;
      Serial.print("  ->  http://");
      Serial.print(MDNS_HOST);
      Serial.println(".local");
    } else {
      Serial.println("  (mDNS failed)");
    }
    if (!wsBegun) {
      wsServer.begin();
      wsBegun = true;
      Serial.println("  WS ready :81");
    }
  }

  if (wsBegun) wsServer.loop();   // drive commands first — lowest latency path
  if (mdnsUp) MDNS.update();
  server.handleClient();

  digitalWrite(LED_BUILTIN, (lastCmd != 0) ? LOW : HIGH);
}
