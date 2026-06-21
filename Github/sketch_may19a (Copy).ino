/*
 * =====================================================================
 *  Inspectie Automata Defecte Componente Industriale
 *  ESP32 + L298N + JGB37-520B + Encoder
 *  ---------------------------------------------------------------------
 *  v5 - Piesa 1,2,3 functionala, configuratii separate per piesa
 * =====================================================================
 */

#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>

// ============ CONFIG WIFI ============
const char* WIFI_SSID = "WIFI";
const char* WIFI_PASS = "parola";  // <-- parola hotspot

// ============ PINI MOTOR ============
#define PIN_ENA   25
#define PIN_IN1   26
#define PIN_IN2   27
#define PIN_ENC_A 32
#define PIN_ENC_B 33

// ============ VITEZE FIXE ============
const int VITEZA_NORMALA = 140;
const int VITEZA_LENTA   = 55;

// ============ VALORI DEFAULT ============
const int  DEFAULT_GRADE      = 180;
const int  DEFAULT_TARGET     = 170;
const int  DEFAULT_FRANARE    = 150;
const bool DEFAULT_CAM_SUS    = true;
const bool DEFAULT_CAM_LAT    = true;
const int  DEFAULT_NR_ROTATII = 4;   // pentru piesa 2 si 3

// ============ STRUCTURA CONFIGURATIE PER PIESA ============
struct PiesaConfig {
  int  grade_rotire;
  int  pulsuri_target;
  int  pulsuri_franare;
  bool cam_sus_activa;
  bool cam_lat_activa;
  int  nr_rotatii;       // folosit la piesa 2 si 3
};

PiesaConfig cfg_piesa1 = {DEFAULT_GRADE, DEFAULT_TARGET, DEFAULT_FRANARE,
                          DEFAULT_CAM_SUS, DEFAULT_CAM_LAT, 0};
PiesaConfig cfg_piesa2 = {DEFAULT_GRADE, DEFAULT_TARGET, DEFAULT_FRANARE,
                          DEFAULT_CAM_SUS, DEFAULT_CAM_LAT, DEFAULT_NR_ROTATII};
PiesaConfig cfg_piesa3 = {DEFAULT_GRADE, DEFAULT_TARGET, DEFAULT_FRANARE,
                          DEFAULT_CAM_SUS, DEFAULT_CAM_LAT, DEFAULT_NR_ROTATII};

// ============ STARE GLOBAL ============
int piesa_activa = 0;  // 0 = niciuna, 1 = piesa1, 2 = piesa2, 3 = piesa3

// ============ STATISTICI EROARE PULSURI ============
int eroare_ultima      = 0;
int eroare_max         = 0;
long eroare_suma_abs   = 0;
int total_rotari       = 0;

// ============ PWM CONFIG ============
const int PWM_FREQ = 1000;
const int PWM_RES  = 8;

// ============ STATE GLOBAL ============
WebServer server(80);
volatile long pulseCount = 0;
int  currentPosition = 0;
bool motorBusy = false;

String pendingAction = "none";

unsigned long lastLaptopPing = 0;
const unsigned long LAPTOP_TIMEOUT_MS = 3000;

const int LOG_MAX = 20;
String logBuffer[LOG_MAX];
int logIndex = 0;

// ============ ENCODER ISR ============
void IRAM_ATTR encoderISR() {
  pulseCount++;
}

// ============ HELPERS ============
void addLog(String msg) {
  unsigned long s = millis() / 1000;
  char ts[16];
  snprintf(ts, sizeof(ts), "[%lu:%02lu]", s / 60, s % 60);
  logBuffer[logIndex] = String(ts) + " " + msg;
  logIndex = (logIndex + 1) % LOG_MAX;
  Serial.println(String(ts) + " " + msg);
}

bool laptopConnected() {
  return (millis() - lastLaptopPing) < LAPTOP_TIMEOUT_MS;
}

PiesaConfig* getActiveCfg() {
  if (piesa_activa == 2) return &cfg_piesa2;
  if (piesa_activa == 3) return &cfg_piesa3;
  return &cfg_piesa1;  // default
}

// ============ CONTROL MOTOR ============
void motorStop() {
  ledcWrite(PIN_ENA, 0);
  digitalWrite(PIN_IN1, LOW);
  digitalWrite(PIN_IN2, LOW);
}

void motorForward(int viteza) {
  digitalWrite(PIN_IN1, HIGH);
  digitalWrite(PIN_IN2, LOW);
  ledcWrite(PIN_ENA, viteza);
}

void roteste(int grade) {
  PiesaConfig* cfg = getActiveCfg();
  int target  = (int)((float)grade * cfg->pulsuri_target  / 180.0);
  int franare = (int)((float)grade * cfg->pulsuri_franare / 180.0);

  addLog("Rotire " + String(grade) + "° (t=" + String(target) +
         ", f=" + String(franare) + ")");
  motorBusy = true;
  pulseCount = 0;

  motorForward(VITEZA_NORMALA);
  unsigned long start = millis();

  while (pulseCount < target) {
    if (pulseCount >= franare) {
      ledcWrite(PIN_ENA, VITEZA_LENTA);
    }
    if (millis() - start > 5000) {
      addLog("EROARE: timeout rotire");
      break;
    }
    delay(1);
  }

  motorStop();
  currentPosition = (currentPosition + grade) % 360;
  motorBusy = false;

  int eroare = (int)pulseCount - target;
  eroare_ultima = eroare;
  total_rotari++;
  eroare_suma_abs += abs(eroare);
  if (abs(eroare) > abs(eroare_max)) eroare_max = eroare;

  addLog("OK (p=" + String(pulseCount) + ", er=" +
         String(eroare >= 0 ? "+" : "") + String(eroare) + ")");
}

// ============ STIL CSS COMUN ============
const char STYLE_CSS[] PROGMEM = R"CSS(
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: 'Segoe UI', 'Inter', 'Helvetica Neue', Arial, sans-serif;
    background: #f5f7fa;
    color: #2c3e50;
    padding: 20px;
    min-height: 100vh;
    font-size: 14px;
    line-height: 1.5;
  }
  .container { max-width: 720px; margin: 0 auto; }
  .header {
    background: #ffffff;
    border: 1px solid #d6dde5;
    border-left: 4px solid #0066cc;
    border-radius: 4px;
    padding: 16px 20px;
    margin-bottom: 20px;
    box-shadow: 0 1px 2px rgba(0,0,0,0.04);
  }
  .header h1 { font-size: 18px; color: #004080; font-weight: 600; margin-bottom: 4px; }
  .header .sub { font-size: 12px; color: #6b7785; }
  .panel {
    background: #ffffff;
    border: 1px solid #d6dde5;
    border-radius: 4px;
    padding: 18px 20px;
    margin-bottom: 16px;
    box-shadow: 0 1px 2px rgba(0,0,0,0.04);
  }
  .panel-title {
    font-size: 12px;
    color: #6b7785;
    font-weight: 600;
    text-transform: uppercase;
    letter-spacing: 0.5px;
    margin-bottom: 14px;
    padding-bottom: 8px;
    border-bottom: 1px solid #e3e8ee;
  }
  .status-line { display: flex; justify-content: space-between; padding: 5px 0; font-size: 13px; }
  .status-line .label { color: #6b7785; }
  .status-line .value { color: #2c3e50; font-weight: 600; }
  .dot { display: inline-block; width: 8px; height: 8px; border-radius: 50%; margin-right: 7px; vertical-align: middle; }
  .dot.ok  { background: #27ae60; box-shadow: 0 0 4px rgba(39,174,96,0.4); }
  .dot.err { background: #e74c3c; box-shadow: 0 0 4px rgba(231,76,60,0.4); }
  button, .btn {
    display: block;
    width: 100%;
    background: #ffffff;
    color: #004080;
    border: 1px solid #c3cdd8;
    border-radius: 4px;
    padding: 14px 18px;
    font-family: inherit;
    font-size: 14px;
    font-weight: 500;
    cursor: pointer;
    margin-bottom: 10px;
    text-align: center;
    text-decoration: none;
    transition: all 0.15s;
  }
  button:hover:not(:disabled), .btn:hover:not(.disabled) {
    background: #0066cc; color: #ffffff; border-color: #0066cc;
  }
  button:disabled, .btn.disabled {
    opacity: 0.4; cursor: not-allowed; background: #f5f7fa; color: #95a5b6;
  }
  button.primary { background: #0066cc; color: #ffffff; border-color: #0066cc; }
  button.primary:hover:not(:disabled) { background: #004080; border-color: #004080; }
  button.warning { border-color: #e67e22; color: #c0392b; }
  button.warning:hover:not(:disabled) { background: #e67e22; color: #ffffff; border-color: #e67e22; }
  button.danger { border-color: #e74c3c; color: #c0392b; }
  button.danger:hover:not(:disabled) { background: #e74c3c; color: #ffffff; border-color: #e74c3c; }
  button.small { padding: 8px 14px; font-size: 12px; margin-top: 6px; }
  .back-btn {
    display: inline-block;
    color: #0066cc;
    background: #ffffff;
    border: 1px solid #c3cdd8;
    border-radius: 4px;
    text-decoration: none;
    font-size: 12px;
    margin-bottom: 14px;
    padding: 6px 12px;
    font-weight: 500;
  }
  .back-btn:hover { background: #0066cc; color: #ffffff; border-color: #0066cc; }
  .calib-row { display: flex; align-items: center; gap: 12px; padding: 8px 0; }
  .calib-row label { flex: 1; color: #2c3e50; font-size: 13px; font-weight: 500; }
  .calib-row input[type=number] {
    width: 110px; background: #ffffff; border: 1px solid #c3cdd8; border-radius: 3px;
    color: #2c3e50; padding: 7px 10px; font-family: inherit; font-size: 13px; text-align: center;
  }
  .calib-row input[type=number]:focus {
    outline: none; border-color: #0066cc; box-shadow: 0 0 0 2px rgba(0,102,204,0.15);
  }
  .calib-row.readonly span {
    width: 110px; text-align: center; color: #95a5b6;
    background: #f5f7fa; border: 1px solid #e3e8ee; border-radius: 3px; padding: 7px 10px; font-size: 13px;
  }
  .cam-row {
    display: flex; align-items: center; gap: 12px; padding: 12px 6px;
    border-bottom: 1px solid #e3e8ee;
  }
  .cam-row:last-child { border-bottom: none; }
  .cam-row input[type=checkbox] { width: 18px; height: 18px; accent-color: #0066cc; cursor: pointer; }
  .cam-row label { flex: 1; color: #2c3e50; font-size: 14px; font-weight: 500; cursor: pointer; user-select: none; }
  .cam-row .cam-info { color: #6b7785; font-size: 11px; font-weight: 400; margin-top: 2px; }
  .warning {
    color: #c0392b; background: #fdedec; border: 1px solid #f5b7b1;
    border-radius: 3px; font-size: 12px; text-align: center; padding: 10px; margin-top: 10px;
  }
  .stat-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
  .stat-box {
    background: #f5f7fa; border: 1px solid #e3e8ee; border-radius: 4px;
    padding: 12px; text-align: center;
  }
  .stat-box .stat-label {
    font-size: 11px; color: #6b7785;
    text-transform: uppercase; letter-spacing: 0.5px; margin-bottom: 6px;
  }
  .stat-box .stat-value {
    font-size: 20px; color: #2c3e50; font-weight: 700; font-variant-numeric: tabular-nums;
  }
  .stat-box .stat-value.good   { color: #27ae60; }
  .stat-box .stat-value.warn   { color: #e67e22; }
  .stat-box .stat-value.bad    { color: #e74c3c; }
  .stat-unit { font-size: 11px; color: #95a5b6; margin-left: 3px; font-weight: 400; }
  .rotatii-row {
    display: flex; gap: 10px; padding: 4px 0;
  }
  .rotatii-row .rot-btn {
    flex: 1; padding: 10px;
    background: #ffffff; border: 1px solid #c3cdd8; border-radius: 4px;
    color: #2c3e50; font-weight: 500; cursor: pointer; transition: all 0.15s;
    font-size: 14px; font-family: inherit;
  }
  .rotatii-row .rot-btn.active {
    background: #0066cc; color: #ffffff; border-color: #0066cc;
  }
  .rotatii-row .rot-btn:hover:not(.active) {
    background: #f5f7fa; border-color: #0066cc;
  }
  .rotatii-info {
    font-size: 11px; color: #6b7785; margin-top: 8px; text-align: center;
  }
  .footer { text-align: center; color: #95a5b6; font-size: 11px; margin-top: 20px; }
)CSS";

// ============ PAGINA 1: SELECTARE PIESA ============
const char PAGE_INDEX[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="ro">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>DetectieDefecte</title>
<style>__STYLE__</style>
</head>
<body>
<div class="container">
  <div class="header">
    <h1>Sistem Inspecție Automată</h1>
    <div class="sub">Selectează piesa pentru inspecție</div>
  </div>

  <div class="panel">
    <div class="panel-title">Conexiuni</div>
    <div class="status-line">
      <span class="label">ESP32</span>
      <span class="value"><span class="dot ok"></span>Online</span>
    </div>
    <div class="status-line">
      <span class="label">Laptop</span>
      <span class="value" id="laptopStatus"><span class="dot err"></span>Offline</span>
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Alege piesa</div>
    <a href="/piesa1" class="btn primary">Piesa 1</a>
    <a href="/piesa2" class="btn primary">Piesa 2</a>
    <a href="/piesa3" class="btn primary">Piesa 3</a>
  </div>

  <div class="footer">Aljabali · ESP32 @ 172.20.10.3</div>
</div>

<script>
async function pollStatus() {
  try {
    const r = await fetch('/status');
    const d = await r.json();
    const lap = document.getElementById('laptopStatus');
    lap.innerHTML = d.laptop ? '<span class="dot ok"></span>Online' : '<span class="dot err"></span>Offline';
  } catch(e) {}
}
setInterval(pollStatus, 1000);
pollStatus();
</script>
</body>
</html>
)HTML";

// ============ PAGINA: OPERATIUNI PIESA 1 ============
const char PAGE_PIESA1[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="ro">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>DetectieDefecte</title>
<style>__STYLE__</style>
</head>
<body>
<div class="container">
  <a href="/" class="back-btn">← Înapoi</a>
  <div class="header">
    <h1>Piesa 1 — Operațiuni</h1>
    <div class="sub">Detecție, antrenare, rotire și configurări</div>
  </div>

  <div class="panel">
    <div class="panel-title">Conexiuni</div>
    <div class="status-line">
      <span class="label">ESP32</span>
      <span class="value"><span class="dot ok"></span>Online</span>
    </div>
    <div class="status-line">
      <span class="label">Laptop</span>
      <span class="value" id="laptopStatus"><span class="dot err"></span>Offline</span>
    </div>
    <div class="status-line">
      <span class="label">Camere active</span>
      <span class="value" id="camActive">-</span>
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Acțiuni</div>
    <button id="btnDetect" class="primary" onclick="detectie()">Detecție defecte</button>
    <button id="btnTrain" onclick="antrenare()">Antrenare model</button>
    <button id="btnRotate" class="warning" onclick="rotire()">Rotire piesă</button>
    <a href="/config1" class="btn">Configurații Piesa 1</a>
    <div id="camWarning" class="warning" style="display:none;">
      Nicio cameră bifată. Mergi la Configurații pentru activare.
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Status</div>
    <div class="status-line">
      <span class="label">Stare</span>
      <span class="value" id="state">idle</span>
    </div>
    <div class="status-line">
      <span class="label">Poziție motor</span>
      <span class="value" id="position">0°</span>
    </div>
    <div class="status-line">
      <span class="label">Acțiune cerută</span>
      <span class="value" id="pending">none</span>
    </div>
  </div>

  <div class="footer">Aljabali · ESP32 @ 172.20.10.3</div>
</div>

<script>
fetch('/set-piesa?p=1', { method: 'POST' });

async function rotire()    { await fetch('/rotate', { method: 'POST' }); }
async function antrenare() { await fetch('/start-antrenare', { method: 'POST' }); }
async function detectie()  { await fetch('/start-detect', { method: 'POST' }); }

async function poll() {
  try {
    const r = await fetch('/status');
    const d = await r.json();
    document.getElementById('state').textContent = d.busy ? 'BUSY' : 'idle';
    document.getElementById('position').textContent = d.position + '°';
    document.getElementById('pending').textContent = d.pending;
    const lap = document.getElementById('laptopStatus');
    lap.innerHTML = d.laptop ? '<span class="dot ok"></span>Online' : '<span class="dot err"></span>Offline';
    let camStr = '';
    if (d.cam_sus && d.cam_lat) camStr = 'Sus + Laterală';
    else if (d.cam_sus) camStr = 'Sus';
    else if (d.cam_lat) camStr = 'Laterală';
    else camStr = 'niciuna';
    document.getElementById('camActive').textContent = camStr;
    const noCam = !d.cam_sus && !d.cam_lat;
    const busy = d.busy || d.pending !== 'none';
    document.getElementById('camWarning').style.display = noCam ? 'block' : 'none';
    document.getElementById('btnDetect').disabled = busy || noCam;
    document.getElementById('btnTrain').disabled = busy || noCam;
    document.getElementById('btnRotate').disabled = busy;
  } catch(e) {}
}
setInterval(poll, 500);
poll();
</script>
</body>
</html>
)HTML";

// ============ PAGINA: CONFIGURATII PIESA 1 ============
const char PAGE_CONFIG1[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="ro">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>DetectieDefecte</title>
<style>__STYLE__</style>
</head>
<body>
<div class="container">
  <a href="/piesa1" class="back-btn">← Înapoi</a>
  <div class="header">
    <h1>Configurări Piesa 1</h1>
    <div class="sub">Parametri rotație, calibrare motor, selecție camere</div>
  </div>

  <div class="panel">
    <div class="panel-title">Camere active</div>
    <div class="cam-row">
      <input type="checkbox" id="camSus" onchange="saveCams()">
      <label for="camSus">Camera Sus<div class="cam-info">USB index 5 — laptop</div></label>
    </div>
    <div class="cam-row">
      <input type="checkbox" id="camLat" onchange="saveCams()">
      <label for="camLat">Camera Laterală<div class="cam-info">USB index 3 — laptop</div></label>
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Rotație</div>
    <div class="calib-row">
      <label>Grade rotație</label>
      <input type="number" id="grade" min="1" max="360" value="180">
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Calibrare motor</div>
    <div class="calib-row">
      <label>Pulsuri target</label>
      <input type="number" id="pTarget" min="1" max="2000" value="170">
    </div>
    <div class="calib-row">
      <label>Pulsuri frânare</label>
      <input type="number" id="pFranare" min="1" max="2000" value="150">
    </div>
    <div class="calib-row readonly"><label>Viteza normală (fix)</label><span>140</span></div>
    <div class="calib-row readonly"><label>Viteza lentă (fix)</label><span>55</span></div>
  </div>

  <div class="panel">
    <button class="primary" onclick="save()">Salvează valori</button>
    <button class="danger small" onclick="reset()">Reset valori implicite</button>
  </div>

  <div class="panel">
    <div class="panel-title">Eroare pulsuri (monitorizare globală)</div>
    <div class="stat-grid">
      <div class="stat-box"><div class="stat-label">Eroare ultimă</div><div class="stat-value" id="erLast">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Eroare medie</div><div class="stat-value" id="erMean">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Eroare maximă</div><div class="stat-value" id="erMax">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Total rotări</div><div class="stat-value" id="erTotal">0</div></div>
    </div>
    <button class="small" style="margin-top:12px;" onclick="resetStats()">Resetează statistici</button>
  </div>

  <div class="footer">Aljabali · ESP32 @ 172.20.10.3</div>
</div>

<script>
fetch('/set-piesa?p=1', { method: 'POST' });

function classifyError(a) { if (a <= 2) return 'good'; if (a <= 5) return 'warn'; return 'bad'; }
function fmtSigned(n) { return (n > 0 ? '+' : '') + n; }

async function loadConfig() {
  try {
    const r = await fetch('/status');
    const d = await r.json();
    document.getElementById('grade').value    = d.grade_rotire;
    document.getElementById('pTarget').value  = d.pulsuri_target;
    document.getElementById('pFranare').value = d.pulsuri_franare;
    document.getElementById('camSus').checked = d.cam_sus;
    document.getElementById('camLat').checked = d.cam_lat;
    updateStats(d);
  } catch(e) {}
}

function updateStats(d) {
  const last = document.getElementById('erLast');
  const mean = document.getElementById('erMean');
  const max  = document.getElementById('erMax');
  const tot  = document.getElementById('erTotal');
  if (d.total_rotari > 0) {
    last.innerHTML = fmtSigned(d.eroare_ultima) + '<span class="stat-unit">p</span>';
    last.className = 'stat-value ' + classifyError(Math.abs(d.eroare_ultima));
    const meanVal = (d.eroare_suma_abs / d.total_rotari).toFixed(1);
    mean.innerHTML = meanVal + '<span class="stat-unit">p</span>';
    mean.className = 'stat-value ' + classifyError(parseFloat(meanVal));
    max.innerHTML = fmtSigned(d.eroare_max) + '<span class="stat-unit">p</span>';
    max.className = 'stat-value ' + classifyError(Math.abs(d.eroare_max));
    tot.textContent = d.total_rotari;
  } else {
    last.innerHTML = mean.innerHTML = max.innerHTML = '—<span class="stat-unit">p</span>';
    tot.textContent = '0';
    last.className = mean.className = max.className = 'stat-value';
  }
}

async function pollStats() {
  try { const r = await fetch('/status'); const d = await r.json(); updateStats(d); } catch(e) {}
}

async function saveCams() {
  const s = document.getElementById('camSus').checked ? 1 : 0;
  const l = document.getElementById('camLat').checked ? 1 : 0;
  await fetch('/cameras?sus=' + s + '&lat=' + l, { method: 'POST' });
}

async function save() {
  const g = document.getElementById('grade').value;
  const t = document.getElementById('pTarget').value;
  const f = document.getElementById('pFranare').value;
  const r = await fetch('/calib?grade=' + g + '&target=' + t + '&franare=' + f, { method: 'POST' });
  if (r.ok) {
    const btn = event.target;
    const old = btn.textContent;
    btn.textContent = 'Salvat ✓';
    setTimeout(() => btn.textContent = old, 1200);
  }
}

async function reset() {
  const r = await fetch('/calib-reset', { method: 'POST' });
  if (r.ok) loadConfig();
}

async function resetStats() {
  const r = await fetch('/stats-reset', { method: 'POST' });
  if (r.ok) pollStats();
}

loadConfig();
setInterval(pollStats, 1000);
</script>
</body>
</html>
)HTML";

// ============ PAGINA: OPERATIUNI PIESA 2 ============
const char PAGE_PIESA2[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="ro">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>DetectieDefecte</title>
<style>__STYLE__</style>
</head>
<body>
<div class="container">
  <a href="/" class="back-btn">← Înapoi</a>
  <div class="header">
    <h1>Piesa 2 — Operațiuni</h1>
    <div class="sub">Detecție, rotire, antrenare și configurări</div>
  </div>

  <div class="panel">
    <div class="panel-title">Conexiuni</div>
    <div class="status-line">
      <span class="label">ESP32</span>
      <span class="value"><span class="dot ok"></span>Online</span>
    </div>
    <div class="status-line">
      <span class="label">Laptop</span>
      <span class="value" id="laptopStatus"><span class="dot err"></span>Offline</span>
    </div>
    <div class="status-line">
      <span class="label">Camere active</span>
      <span class="value" id="camActive">-</span>
    </div>
    <div class="status-line">
      <span class="label">Rotații antrenare</span>
      <span class="value" id="nrRot">-</span>
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Acțiuni</div>
    <button id="btnDetect" class="primary" onclick="detectie()">Detectare defect</button>
    <button id="btnRotate" class="warning" onclick="rotire()">Rotire platformă</button>
    <button id="btnTrain" onclick="antrenare()">Antrenare model</button>
    <a href="/config2" class="btn">Configurații Piesa 2</a>
    <div id="camWarning" class="warning" style="display:none;">
      Nicio cameră bifată. Mergi la Configurații pentru activare.
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Status</div>
    <div class="status-line">
      <span class="label">Stare</span>
      <span class="value" id="state">idle</span>
    </div>
    <div class="status-line">
      <span class="label">Poziție motor</span>
      <span class="value" id="position">0°</span>
    </div>
    <div class="status-line">
      <span class="label">Acțiune cerută</span>
      <span class="value" id="pending">none</span>
    </div>
  </div>

  <div class="footer">Aljabali · ESP32 @ 172.20.10.3</div>
</div>

<script>
fetch('/set-piesa?p=2', { method: 'POST' });

async function rotire()    { await fetch('/rotate', { method: 'POST' }); }
async function antrenare() { await fetch('/start-antrenare', { method: 'POST' }); }
async function detectie()  { await fetch('/start-detect', { method: 'POST' }); }

async function poll() {
  try {
    const r = await fetch('/status');
    const d = await r.json();
    document.getElementById('state').textContent = d.busy ? 'BUSY' : 'idle';
    document.getElementById('position').textContent = d.position + '°';
    document.getElementById('pending').textContent = d.pending;
    const lap = document.getElementById('laptopStatus');
    lap.innerHTML = d.laptop ? '<span class="dot ok"></span>Online' : '<span class="dot err"></span>Offline';
    let camStr = '';
    if (d.cam_sus && d.cam_lat) camStr = 'Sus + Laterală';
    else if (d.cam_sus) camStr = 'Sus';
    else if (d.cam_lat) camStr = 'Laterală';
    else camStr = 'niciuna';
    document.getElementById('camActive').textContent = camStr;
    document.getElementById('nrRot').textContent = d.nr_rotatii + ' (' + (d.nr_rotatii === 0 ? 'fără rotire' : 'pas ' + (360/d.nr_rotatii) + '°') + ')';
    const noCam = !d.cam_sus && !d.cam_lat;
    const busy = d.busy || d.pending !== 'none';
    document.getElementById('camWarning').style.display = noCam ? 'block' : 'none';
    document.getElementById('btnDetect').disabled = busy || noCam;
    document.getElementById('btnTrain').disabled = busy || noCam;
    document.getElementById('btnRotate').disabled = busy;
  } catch(e) {}
}
setInterval(poll, 500);
poll();
</script>
</body>
</html>
)HTML";

// ============ PAGINA: CONFIGURATII PIESA 2 ============
const char PAGE_CONFIG2[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="ro">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>DetectieDefecte</title>
<style>__STYLE__</style>
</head>
<body>
<div class="container">
  <a href="/piesa2" class="back-btn">← Înapoi</a>
  <div class="header">
    <h1>Configurări Piesa 2</h1>
    <div class="sub">Parametri, calibrare, camere, rotații antrenare</div>
  </div>

  <div class="panel">
    <div class="panel-title">Camere active</div>
    <div class="cam-row">
      <input type="checkbox" id="camSus" onchange="saveCams()">
      <label for="camSus">Camera Sus<div class="cam-info">USB index 5 — laptop</div></label>
    </div>
    <div class="cam-row">
      <input type="checkbox" id="camLat" onchange="saveCams()">
      <label for="camLat">Camera Laterală<div class="cam-info">USB index 3 — laptop</div></label>
    </div>
    <button class="small" style="margin-top:12px;" onclick="testCam()">Test cameră (live)</button>
  </div>

  <div class="panel">
    <div class="panel-title">Antrenare — număr rotații</div>
    <div class="rotatii-row">
      <button class="rot-btn" data-val="0" onclick="setRot(0)">0</button>
      <button class="rot-btn" data-val="2" onclick="setRot(2)">2</button>
      <button class="rot-btn" data-val="4" onclick="setRot(4)">4</button>
      <button class="rot-btn" data-val="6" onclick="setRot(6)">6</button>
    </div>
    <div class="rotatii-info" id="rotInfo">25 poze fără rotire</div>
  </div>

  <div class="panel">
    <div class="panel-title">Rotație</div>
    <div class="calib-row">
      <label>Grade rotație</label>
      <input type="number" id="grade" min="1" max="360" value="180">
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Calibrare motor</div>
    <div class="calib-row">
      <label>Pulsuri target</label>
      <input type="number" id="pTarget" min="1" max="2000" value="170">
    </div>
    <div class="calib-row">
      <label>Pulsuri frânare</label>
      <input type="number" id="pFranare" min="1" max="2000" value="150">
    </div>
    <div class="calib-row readonly"><label>Viteza normală (fix)</label><span>140</span></div>
    <div class="calib-row readonly"><label>Viteza lentă (fix)</label><span>55</span></div>
  </div>

  <div class="panel">
    <button class="primary" onclick="save()">Salvează valori</button>
    <button class="danger small" onclick="reset()">Reset valori implicite</button>
  </div>

  <div class="panel">
    <div class="panel-title">Eroare pulsuri (monitorizare globală)</div>
    <div class="stat-grid">
      <div class="stat-box"><div class="stat-label">Eroare ultimă</div><div class="stat-value" id="erLast">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Eroare medie</div><div class="stat-value" id="erMean">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Eroare maximă</div><div class="stat-value" id="erMax">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Total rotări</div><div class="stat-value" id="erTotal">0</div></div>
    </div>
    <button class="small" style="margin-top:12px;" onclick="resetStats()">Resetează statistici</button>
  </div>

  <div class="footer">Aljabali · ESP32 @ 172.20.10.3</div>
</div>

<script>
fetch('/set-piesa?p=2', { method: 'POST' });

function classifyError(a) { if (a <= 2) return 'good'; if (a <= 5) return 'warn'; return 'bad'; }
function fmtSigned(n) { return (n > 0 ? '+' : '') + n; }

function updateRotInfo(n) {
  const info = document.getElementById('rotInfo');
  if (n === 0) {
    info.textContent = '25 poze, fără rotire (1 unghi)';
  } else {
    info.textContent = '25 poze × ' + n + ' unghiuri = ' + (25 * n) + ' poze/cameră (pas ' + (360/n) + '°)';
  }
  document.querySelectorAll('.rot-btn').forEach(b => {
    b.classList.toggle('active', parseInt(b.dataset.val) === n);
  });
}

async function loadConfig() {
  try {
    const r = await fetch('/status');
    const d = await r.json();
    document.getElementById('grade').value    = d.grade_rotire;
    document.getElementById('pTarget').value  = d.pulsuri_target;
    document.getElementById('pFranare').value = d.pulsuri_franare;
    document.getElementById('camSus').checked = d.cam_sus;
    document.getElementById('camLat').checked = d.cam_lat;
    updateRotInfo(d.nr_rotatii);
    updateStats(d);
  } catch(e) {}
}

function updateStats(d) {
  const last = document.getElementById('erLast');
  const mean = document.getElementById('erMean');
  const max  = document.getElementById('erMax');
  const tot  = document.getElementById('erTotal');
  if (d.total_rotari > 0) {
    last.innerHTML = fmtSigned(d.eroare_ultima) + '<span class="stat-unit">p</span>';
    last.className = 'stat-value ' + classifyError(Math.abs(d.eroare_ultima));
    const meanVal = (d.eroare_suma_abs / d.total_rotari).toFixed(1);
    mean.innerHTML = meanVal + '<span class="stat-unit">p</span>';
    mean.className = 'stat-value ' + classifyError(parseFloat(meanVal));
    max.innerHTML = fmtSigned(d.eroare_max) + '<span class="stat-unit">p</span>';
    max.className = 'stat-value ' + classifyError(Math.abs(d.eroare_max));
    tot.textContent = d.total_rotari;
  } else {
    last.innerHTML = mean.innerHTML = max.innerHTML = '—<span class="stat-unit">p</span>';
    tot.textContent = '0';
    last.className = mean.className = max.className = 'stat-value';
  }
}

async function pollStats() {
  try { const r = await fetch('/status'); const d = await r.json(); updateStats(d); } catch(e) {}
}

async function setRot(n) {
  await fetch('/set-rotatii?n=' + n, { method: 'POST' });
  updateRotInfo(n);
}

async function saveCams() {
  const s = document.getElementById('camSus').checked ? 1 : 0;
  const l = document.getElementById('camLat').checked ? 1 : 0;
  await fetch('/cameras?sus=' + s + '&lat=' + l, { method: 'POST' });
}

async function save() {
  const g = document.getElementById('grade').value;
  const t = document.getElementById('pTarget').value;
  const f = document.getElementById('pFranare').value;
  const r = await fetch('/calib?grade=' + g + '&target=' + t + '&franare=' + f, { method: 'POST' });
  if (r.ok) {
    const btn = event.target;
    const old = btn.textContent;
    btn.textContent = 'Salvat ✓';
    setTimeout(() => btn.textContent = old, 1200);
  }
}

async function reset() {
  const r = await fetch('/calib-reset', { method: 'POST' });
  if (r.ok) loadConfig();
}

async function resetStats() {
  const r = await fetch('/stats-reset', { method: 'POST' });
  if (r.ok) pollStats();
}

async function testCam() {
  const btn = event.target;
  const old = btn.textContent;
  btn.textContent = 'Pornesc test cameră...';
  btn.disabled = true;
  await fetch('/test-camera', { method: 'POST' });
  setTimeout(() => { btn.textContent = old; btn.disabled = false; }, 1500);
}

loadConfig();
setInterval(pollStats, 1000);
</script>
</body>
</html>
)HTML";

// ============ PAGINA: OPERATIUNI PIESA 3 ============
const char PAGE_PIESA3[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="ro">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>DetectieDefecte</title>
<style>__STYLE__</style>
</head>
<body>
<div class="container">
  <a href="/" class="back-btn">← Înapoi</a>
  <div class="header">
    <h1>Piesa 3 — Operațiuni</h1>
    <div class="sub">Detecție, rotire, antrenare și configurări</div>
  </div>

  <div class="panel">
    <div class="panel-title">Conexiuni</div>
    <div class="status-line">
      <span class="label">ESP32</span>
      <span class="value"><span class="dot ok"></span>Online</span>
    </div>
    <div class="status-line">
      <span class="label">Laptop</span>
      <span class="value" id="laptopStatus"><span class="dot err"></span>Offline</span>
    </div>
    <div class="status-line">
      <span class="label">Camere active</span>
      <span class="value" id="camActive">-</span>
    </div>
    <div class="status-line">
      <span class="label">Rotații antrenare</span>
      <span class="value" id="nrRot">-</span>
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Acțiuni</div>
    <button id="btnDetect" class="primary" onclick="detectie()">Detectare defect</button>
    <button id="btnRotate" class="warning" onclick="rotire()">Rotire platformă</button>
    <button id="btnTrain" onclick="antrenare()">Antrenare model</button>
    <a href="/config3" class="btn">Configurații Piesa 3</a>
    <div id="camWarning" class="warning" style="display:none;">
      Nicio cameră bifată. Mergi la Configurații pentru activare.
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Status</div>
    <div class="status-line">
      <span class="label">Stare</span>
      <span class="value" id="state">idle</span>
    </div>
    <div class="status-line">
      <span class="label">Poziție motor</span>
      <span class="value" id="position">0°</span>
    </div>
    <div class="status-line">
      <span class="label">Acțiune cerută</span>
      <span class="value" id="pending">none</span>
    </div>
  </div>

  <div class="footer">Aljabali · ESP32 @ 172.20.10.3</div>
</div>

<script>
fetch('/set-piesa?p=3', { method: 'POST' });

async function rotire()    { await fetch('/rotate', { method: 'POST' }); }
async function antrenare() { await fetch('/start-antrenare', { method: 'POST' }); }
async function detectie()  { await fetch('/start-detect', { method: 'POST' }); }

async function poll() {
  try {
    const r = await fetch('/status');
    const d = await r.json();
    document.getElementById('state').textContent = d.busy ? 'BUSY' : 'idle';
    document.getElementById('position').textContent = d.position + '°';
    document.getElementById('pending').textContent = d.pending;
    const lap = document.getElementById('laptopStatus');
    lap.innerHTML = d.laptop ? '<span class="dot ok"></span>Online' : '<span class="dot err"></span>Offline';
    let camStr = '';
    if (d.cam_sus && d.cam_lat) camStr = 'Sus + Laterală';
    else if (d.cam_sus) camStr = 'Sus';
    else if (d.cam_lat) camStr = 'Laterală';
    else camStr = 'niciuna';
    document.getElementById('camActive').textContent = camStr;
    document.getElementById('nrRot').textContent = d.nr_rotatii + ' (' + (d.nr_rotatii === 0 ? 'fără rotire' : 'pas ' + (360/d.nr_rotatii) + '°') + ')';
    const noCam = !d.cam_sus && !d.cam_lat;
    const busy = d.busy || d.pending !== 'none';
    document.getElementById('camWarning').style.display = noCam ? 'block' : 'none';
    document.getElementById('btnDetect').disabled = busy || noCam;
    document.getElementById('btnTrain').disabled = busy || noCam;
    document.getElementById('btnRotate').disabled = busy;
  } catch(e) {}
}
setInterval(poll, 500);
poll();
</script>
</body>
</html>
)HTML";

// ============ PAGINA: CONFIGURATII PIESA 3 ============
const char PAGE_CONFIG3[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="ro">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>DetectieDefecte</title>
<style>__STYLE__</style>
</head>
<body>
<div class="container">
  <a href="/piesa3" class="back-btn">← Înapoi</a>
  <div class="header">
    <h1>Configurări Piesa 3</h1>
    <div class="sub">Parametri, calibrare, camere, rotații antrenare</div>
  </div>

  <div class="panel">
    <div class="panel-title">Camere active</div>
    <div class="cam-row">
      <input type="checkbox" id="camSus" onchange="saveCams()">
      <label for="camSus">Camera Sus<div class="cam-info">USB index 5 — laptop</div></label>
    </div>
    <div class="cam-row">
      <input type="checkbox" id="camLat" onchange="saveCams()">
      <label for="camLat">Camera Laterală<div class="cam-info">USB index 3 — laptop</div></label>
    </div>
    <button class="small" style="margin-top:12px;" onclick="testCam()">Test cameră (live)</button>
  </div>

  <div class="panel">
    <div class="panel-title">Antrenare — număr rotații</div>
    <div class="rotatii-row">
      <button class="rot-btn" data-val="0" onclick="setRot(0)">0</button>
      <button class="rot-btn" data-val="2" onclick="setRot(2)">2</button>
      <button class="rot-btn" data-val="4" onclick="setRot(4)">4</button>
      <button class="rot-btn" data-val="6" onclick="setRot(6)">6</button>
    </div>
    <div class="rotatii-info" id="rotInfo">25 poze fără rotire</div>
  </div>

  <div class="panel">
    <div class="panel-title">Rotație</div>
    <div class="calib-row">
      <label>Grade rotație</label>
      <input type="number" id="grade" min="1" max="360" value="180">
    </div>
  </div>

  <div class="panel">
    <div class="panel-title">Calibrare motor</div>
    <div class="calib-row">
      <label>Pulsuri target</label>
      <input type="number" id="pTarget" min="1" max="2000" value="170">
    </div>
    <div class="calib-row">
      <label>Pulsuri frânare</label>
      <input type="number" id="pFranare" min="1" max="2000" value="150">
    </div>
    <div class="calib-row readonly"><label>Viteza normală (fix)</label><span>140</span></div>
    <div class="calib-row readonly"><label>Viteza lentă (fix)</label><span>55</span></div>
  </div>

  <div class="panel">
    <button class="primary" onclick="save()">Salvează valori</button>
    <button class="danger small" onclick="reset()">Reset valori implicite</button>
  </div>

  <div class="panel">
    <div class="panel-title">Eroare pulsuri (monitorizare globală)</div>
    <div class="stat-grid">
      <div class="stat-box"><div class="stat-label">Eroare ultimă</div><div class="stat-value" id="erLast">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Eroare medie</div><div class="stat-value" id="erMean">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Eroare maximă</div><div class="stat-value" id="erMax">—<span class="stat-unit">p</span></div></div>
      <div class="stat-box"><div class="stat-label">Total rotări</div><div class="stat-value" id="erTotal">0</div></div>
    </div>
    <button class="small" style="margin-top:12px;" onclick="resetStats()">Resetează statistici</button>
  </div>

  <div class="footer">Aljabali · ESP32 @ 172.20.10.3</div>
</div>

<script>
fetch('/set-piesa?p=3', { method: 'POST' });

function classifyError(a) { if (a <= 2) return 'good'; if (a <= 5) return 'warn'; return 'bad'; }
function fmtSigned(n) { return (n > 0 ? '+' : '') + n; }

function updateRotInfo(n) {
  const info = document.getElementById('rotInfo');
  if (n === 0) {
    info.textContent = '25 poze, fără rotire (1 unghi)';
  } else {
    info.textContent = '25 poze × ' + n + ' unghiuri = ' + (25 * n) + ' poze/cameră (pas ' + (360/n) + '°)';
  }
  document.querySelectorAll('.rot-btn').forEach(b => {
    b.classList.toggle('active', parseInt(b.dataset.val) === n);
  });
}

async function loadConfig() {
  try {
    const r = await fetch('/status');
    const d = await r.json();
    document.getElementById('grade').value    = d.grade_rotire;
    document.getElementById('pTarget').value  = d.pulsuri_target;
    document.getElementById('pFranare').value = d.pulsuri_franare;
    document.getElementById('camSus').checked = d.cam_sus;
    document.getElementById('camLat').checked = d.cam_lat;
    updateRotInfo(d.nr_rotatii);
    updateStats(d);
  } catch(e) {}
}

function updateStats(d) {
  const last = document.getElementById('erLast');
  const mean = document.getElementById('erMean');
  const max  = document.getElementById('erMax');
  const tot  = document.getElementById('erTotal');
  if (d.total_rotari > 0) {
    last.innerHTML = fmtSigned(d.eroare_ultima) + '<span class="stat-unit">p</span>';
    last.className = 'stat-value ' + classifyError(Math.abs(d.eroare_ultima));
    const meanVal = (d.eroare_suma_abs / d.total_rotari).toFixed(1);
    mean.innerHTML = meanVal + '<span class="stat-unit">p</span>';
    mean.className = 'stat-value ' + classifyError(parseFloat(meanVal));
    max.innerHTML = fmtSigned(d.eroare_max) + '<span class="stat-unit">p</span>';
    max.className = 'stat-value ' + classifyError(Math.abs(d.eroare_max));
    tot.textContent = d.total_rotari;
  } else {
    last.innerHTML = mean.innerHTML = max.innerHTML = '—<span class="stat-unit">p</span>';
    tot.textContent = '0';
    last.className = mean.className = max.className = 'stat-value';
  }
}

async function pollStats() {
  try { const r = await fetch('/status'); const d = await r.json(); updateStats(d); } catch(e) {}
}

async function setRot(n) {
  await fetch('/set-rotatii?n=' + n, { method: 'POST' });
  updateRotInfo(n);
}

async function saveCams() {
  const s = document.getElementById('camSus').checked ? 1 : 0;
  const l = document.getElementById('camLat').checked ? 1 : 0;
  await fetch('/cameras?sus=' + s + '&lat=' + l, { method: 'POST' });
}

async function save() {
  const g = document.getElementById('grade').value;
  const t = document.getElementById('pTarget').value;
  const f = document.getElementById('pFranare').value;
  const r = await fetch('/calib?grade=' + g + '&target=' + t + '&franare=' + f, { method: 'POST' });
  if (r.ok) {
    const btn = event.target;
    const old = btn.textContent;
    btn.textContent = 'Salvat ✓';
    setTimeout(() => btn.textContent = old, 1200);
  }
}

async function reset() {
  const r = await fetch('/calib-reset', { method: 'POST' });
  if (r.ok) loadConfig();
}

async function resetStats() {
  const r = await fetch('/stats-reset', { method: 'POST' });
  if (r.ok) pollStats();
}

async function testCam() {
  const btn = event.target;
  const old = btn.textContent;
  btn.textContent = 'Pornesc test cameră...';
  btn.disabled = true;
  await fetch('/test-camera', { method: 'POST' });
  setTimeout(() => { btn.textContent = old; btn.disabled = false; }, 1500);
}

loadConfig();
setInterval(pollStats, 1000);
</script>
</body>
</html>
)HTML";

// ============ HANDLERS HTTP ============
void sendPage(const char* page) {
  String html = FPSTR(page);
  String css = FPSTR(STYLE_CSS);
  html.replace("__STYLE__", css);
  server.send(200, "text/html", html);
}

void handleRoot()    { sendPage(PAGE_INDEX); }
void handlePiesa1()  { sendPage(PAGE_PIESA1); }
void handleConfig1() { sendPage(PAGE_CONFIG1); }
void handlePiesa2()  { sendPage(PAGE_PIESA2); }
void handleConfig2() { sendPage(PAGE_CONFIG2); }
void handlePiesa3()  { sendPage(PAGE_PIESA3); }
void handleConfig3() { sendPage(PAGE_CONFIG3); }

void handleStatus() {
  PiesaConfig* cfg = getActiveCfg();
  StaticJsonDocument<768> doc;
  doc["busy"]            = motorBusy;
  doc["position"]        = currentPosition;
  doc["pending"]         = pendingAction;
  doc["piesa"]           = piesa_activa;
  doc["grade_rotire"]    = cfg->grade_rotire;
  doc["pulsuri_target"]  = cfg->pulsuri_target;
  doc["pulsuri_franare"] = cfg->pulsuri_franare;
  doc["cam_sus"]         = cfg->cam_sus_activa;
  doc["cam_lat"]         = cfg->cam_lat_activa;
  doc["nr_rotatii"]      = cfg->nr_rotatii;
  doc["laptop"]          = laptopConnected();
  doc["eroare_ultima"]   = eroare_ultima;
  doc["eroare_max"]      = eroare_max;
  doc["eroare_suma_abs"] = eroare_suma_abs;
  doc["total_rotari"]    = total_rotari;

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleSetPiesa() {
  int p = server.hasArg("p") ? server.arg("p").toInt() : 0;
  if (p == 1 || p == 2 || p == 3) {
    piesa_activa = p;
    addLog("Piesa activa: " + String(p));
  }
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

void handleRotate() {
  if (motorBusy) {
    server.send(409, "application/json", "{\"error\":\"busy\"}");
    return;
  }
  PiesaConfig* cfg = getActiveCfg();
  int grade = cfg->grade_rotire;
  if (server.hasArg("grade")) grade = server.arg("grade").toInt();
  roteste(grade);
  server.send(200, "application/json", "{\"status\":\"done\"}");
}

void handleStartAntrenare() {
  PiesaConfig* cfg = getActiveCfg();
  if (!cfg->cam_sus_activa && !cfg->cam_lat_activa) {
    server.send(400, "application/json", "{\"error\":\"no_camera\"}");
    return;
  }
  pendingAction = "antrenare";
  addLog("UI: antrenare ceruta (piesa " + String(piesa_activa) + ")");
  server.send(200, "application/json", "{\"status\":\"queued\"}");
}

void handleStartDetect() {
  PiesaConfig* cfg = getActiveCfg();
  if (!cfg->cam_sus_activa && !cfg->cam_lat_activa) {
    server.send(400, "application/json", "{\"error\":\"no_camera\"}");
    return;
  }
  pendingAction = "detect";
  addLog("UI: detectie ceruta (piesa " + String(piesa_activa) + ")");
  server.send(200, "application/json", "{\"status\":\"queued\"}");
}

void handleTestCamera() {
  PiesaConfig* cfg = getActiveCfg();
  if (!cfg->cam_sus_activa && !cfg->cam_lat_activa) {
    server.send(400, "application/json", "{\"error\":\"no_camera\"}");
    return;
  }
  pendingAction = "test_camera";
  addLog("UI: test camera ceruta");
  server.send(200, "application/json", "{\"status\":\"queued\"}");
}

void handleCalib() {
  PiesaConfig* cfg = getActiveCfg();
  if (server.hasArg("grade"))   cfg->grade_rotire    = server.arg("grade").toInt();
  if (server.hasArg("target"))  cfg->pulsuri_target  = server.arg("target").toInt();
  if (server.hasArg("franare")) cfg->pulsuri_franare = server.arg("franare").toInt();
  addLog("Calib P" + String(piesa_activa) + ": g=" + String(cfg->grade_rotire) +
         " t=" + String(cfg->pulsuri_target) + " f=" + String(cfg->pulsuri_franare));
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

void handleCameras() {
  PiesaConfig* cfg = getActiveCfg();
  if (server.hasArg("sus")) cfg->cam_sus_activa = (server.arg("sus") == "1");
  if (server.hasArg("lat")) cfg->cam_lat_activa = (server.arg("lat") == "1");
  addLog("Cam P" + String(piesa_activa) + ": sus=" +
         String(cfg->cam_sus_activa ? "1" : "0") + " lat=" + String(cfg->cam_lat_activa ? "1" : "0"));
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

void handleSetRotatii() {
  if (server.hasArg("n")) {
    int n = server.arg("n").toInt();
    if (n == 0 || n == 2 || n == 4 || n == 6) {
      getActiveCfg()->nr_rotatii = n;
      addLog("P" + String(piesa_activa) + ": nr_rotatii=" + String(n));
    }
  }
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

void handleCalibReset() {
  PiesaConfig* cfg = getActiveCfg();
  cfg->grade_rotire    = DEFAULT_GRADE;
  cfg->pulsuri_target  = DEFAULT_TARGET;
  cfg->pulsuri_franare = DEFAULT_FRANARE;
  cfg->cam_sus_activa  = DEFAULT_CAM_SUS;
  cfg->cam_lat_activa  = DEFAULT_CAM_LAT;
  if (piesa_activa == 2 || piesa_activa == 3) cfg->nr_rotatii = DEFAULT_NR_ROTATII;
  addLog("Reset P" + String(piesa_activa));
  server.send(200, "application/json", "{\"status\":\"reset\"}");
}

void handleStatsReset() {
  eroare_ultima = eroare_max = 0;
  eroare_suma_abs = 0;
  total_rotari = 0;
  addLog("Stats: RESET");
  server.send(200, "application/json", "{\"status\":\"reset\"}");
}

void handleAck() {
  addLog("LAPTOP: ACK " + pendingAction);
  pendingAction = "none";
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

void handlePing() {
  lastLaptopPing = millis();
  server.send(200, "application/json", "{\"status\":\"pong\"}");
}

// ============ SETUP ============
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n>> INSPECT_CTRL v5 boot");

  pinMode(PIN_IN1, OUTPUT);
  pinMode(PIN_IN2, OUTPUT);
  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);

  ledcAttach(PIN_ENA, PWM_FREQ, PWM_RES);
  motorStop();

  attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), encoderISR, RISING);

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print(">> WiFi connect");
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();
  Serial.print(">> IP: ");
  Serial.println(WiFi.localIP());

  // rute pagini
  server.on("/",        handleRoot);
  server.on("/piesa1",  handlePiesa1);
  server.on("/config1", handleConfig1);
  server.on("/piesa2",  handlePiesa2);
  server.on("/config2", handleConfig2);
  server.on("/piesa3",  handlePiesa3);
  server.on("/config3", handleConfig3);

  // rute API
  server.on("/status",          HTTP_GET,  handleStatus);
  server.on("/set-piesa",       HTTP_POST, handleSetPiesa);
  server.on("/rotate",          HTTP_POST, handleRotate);
  server.on("/start-antrenare", HTTP_POST, handleStartAntrenare);
  server.on("/start-detect",    HTTP_POST, handleStartDetect);
  server.on("/test-camera",     HTTP_POST, handleTestCamera);
  server.on("/calib",           HTTP_POST, handleCalib);
  server.on("/calib-reset",     HTTP_POST, handleCalibReset);
  server.on("/cameras",         HTTP_POST, handleCameras);
  server.on("/set-rotatii",     HTTP_POST, handleSetRotatii);
  server.on("/stats-reset",     HTTP_POST, handleStatsReset);
  server.on("/ack",             HTTP_POST, handleAck);
  server.on("/ping",            HTTP_POST, handlePing);
  server.on("/ping",            HTTP_GET,  handlePing);

  server.begin();
  addLog("Sistem online @ " + WiFi.localIP().toString());
}

void loop() {
  server.handleClient();
}
