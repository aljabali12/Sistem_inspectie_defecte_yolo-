"""
yolo_worker.py - Worker laptop pentru sistemul de inspectie
v3 - suport multi-piesa (piesa1, piesa2)
   - alege modelul corect dupa piesa activa pe ESP32
   - antrenare cu nr_rotatii variabil pentru piesa 2 (0, 2, 4, 6)
   - actiune test_camera (fereastra OpenCV live, fara YOLO)
   - poze salvate cu prefix piesa1_/piesa2_
"""

import os
import time
import requests
import cv2
from datetime import datetime
from ultralytics import YOLO
from config import (
    ESP32_URL, CAM_SUS_INDEX, CAM_LAT_INDEX, CAM_WARMUP_FRAMES,
    ANTRENARE_NR_UNGHIURI_P1, ANTRENARE_POZE_PER_UNGHI,
    MODELS, CONF_THRESHOLD, DATASET_DIR
)

POLL_INTERVAL = 0.5
PING_INTERVAL = 1.0

os.makedirs(DATASET_DIR, exist_ok=True)

last_ping = 0
# cache modele incarcate (incarcam o singura data per sesiune)
loaded_models = {}

# ============ HELPERS ============
def log(msg):
    ts = datetime.now().strftime("%H:%M:%S")
    print(f"[{ts}] {msg}")

def ping_esp32():
    global last_ping
    if time.time() - last_ping < PING_INTERVAL:
        return
    try:
        requests.post(f"{ESP32_URL}/ping", timeout=1)
        last_ping = time.time()
    except requests.RequestException:
        pass

def get_status():
    try:
        r = requests.get(f"{ESP32_URL}/status", timeout=2)
        return r.json()
    except requests.RequestException:
        return None

def ack():
    try:
        requests.post(f"{ESP32_URL}/ack", timeout=2)
    except requests.RequestException:
        log("EROARE: ACK esuat")

def cere_rotire(grade):
    log(f">> Rotire {grade}° ...")
    try:
        r = requests.post(f"{ESP32_URL}/rotate?grade={grade}", timeout=15)
        if r.status_code == 200:
            log("   rotire OK")
            return True
        log(f"   rotire ESUATA: {r.status_code}")
        return False
    except requests.RequestException as e:
        log(f"   rotire ESUATA: {e}")
        return False

def piesa_name(status):
    """Numele piesei active pe baza statusului ESP32."""
    p = status.get("piesa", 0)
    if p == 1: return "piesa1"
    if p == 2: return "piesa2"
    if p == 3: return "piesa3"
    return "necunoscut"

# ============ CAMERE ============
def open_camera(idx, eticheta):
    log(f"  Incerc {eticheta} (video{idx})...")
    cap = cv2.VideoCapture(idx)
    if not cap.isOpened():
        log(f"  EROARE: nu pot deschide {eticheta} (video{idx})")
        return None

    # MJPEG comprimat reduce bandwidth USB ~5x
    cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc('M', 'J', 'P', 'G'))
    cap.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
    cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)
    cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)

    # warmup + test cadre reale
    real_frame = False
    for _ in range(CAM_WARMUP_FRAMES):
        ret, f = cap.read()
        if ret and f is not None and f.size > 0:
            real_frame = True
        time.sleep(0.05)

    if not real_frame:
        log(f"  EROARE: {eticheta} (video{idx}) deschisa dar NU produce cadre (device fantoma)")
        cap.release()
        return None

    log(f"  {eticheta} (video{idx}) deschisa OK (MJPEG 640x480)")
    return cap

def build_cameras(status):
    cameras = []
    cam_sus = status.get("cam_sus", False)
    cam_lat = status.get("cam_lat", False)
    log(f"  Selectie UI: cam_sus={cam_sus}, cam_lat={cam_lat}")
    if cam_sus:
        cap = open_camera(CAM_SUS_INDEX, "Camera Sus")
        if cap is not None:
            cameras.append((cap, "Camera Sus", "sus"))
    if cam_lat:
        cap = open_camera(CAM_LAT_INDEX, "Camera Laterala")
        if cap is not None:
            cameras.append((cap, "Camera Laterala", "lat"))
    return cameras

def release_cameras(cameras):
    for cap, _, _ in cameras:
        cap.release()

# ============ MODEL LOADING ============
def load_model_for_piesa(piesa_key):
    """Incarca model corespunzator piesei active. Returns None daca lipseste."""
    if piesa_key in loaded_models:
        return loaded_models[piesa_key]

    path = MODELS.get(piesa_key)
    if not path or not os.path.exists(path):
        log(f"  EROARE: model lipsa pentru {piesa_key} ({path})")
        log(f"  Antreneaza intai cu: python train_yolo_{piesa_key}.py")
        return None

    log(f"  Incarc model {piesa_key}: {path}")
    m = YOLO(path)
    loaded_models[piesa_key] = m
    log(f"  Model {piesa_key} incarcat")
    return m

# ============ ACTIUNE: TEST CAMERA (fara YOLO) ============
def action_test_camera(status):
    log("=== TEST CAMERA (live OpenCV, apasa Q pentru oprire) ===")

    cameras = build_cameras(status)
    if not cameras:
        log("ABANDONEZ: nicio camera activa/disponibila")
        return

    log(f"  Camere active: {len(cameras)}")

    for _, eticheta, _ in cameras:
        cv2.namedWindow(f"{eticheta} - TEST [Q=quit]", cv2.WINDOW_NORMAL)

    try:
        while True:
            for cap, eticheta, _ in cameras:
                ret, f = cap.read()
                if ret and f is not None:
                    cv2.imshow(f"{eticheta} - TEST [Q=quit]", f)

            ping_esp32()

            if cv2.waitKey(1) & 0xFF == ord('q'):
                log("Q apasat -> opresc test camera")
                break
    finally:
        release_cameras(cameras)
        cv2.destroyAllWindows()
        log("=== TEST CAMERA INCHEIATA ===\n")

# ============ ACTIUNE: ANTRENARE (capturare dataset) ============
def action_antrenare(status):
    pname = piesa_name(status)
    n_poze = ANTRENARE_POZE_PER_UNGHI

    # alegere numar unghiuri in functie de piesa
    if pname == "piesa1":
        n_unghiuri = ANTRENARE_NR_UNGHIURI_P1
    elif pname == "piesa2" or pname == "piesa3":
        # piesa 2 si 3 - nr_rotatii vine de pe ESP32 (0, 2, 4, 6)
        nr = status.get("nr_rotatii", 0)
        if nr == 0:
            n_unghiuri = 1  # o singura sesiune, fara rotire
        else:
            n_unghiuri = nr
    else:
        log(f"ABANDONEZ: piesa necunoscuta ({status.get('piesa')})")
        return

    log(f"=== ANTRENARE {pname.upper()}: {n_unghiuri} unghi(uri) x {n_poze} poze ===")

    cameras = build_cameras(status)
    if not cameras:
        log("ABANDONEZ: nicio camera activa/disponibila")
        return

    pas_grade = round(360 / n_unghiuri) if n_unghiuri > 1 else 0
    log(f"  Pas rotire: {pas_grade}° (0 = fara rotire)")
    log(f"  Camere active: {len(cameras)}")
    log(f"  Total estimat: {n_unghiuri * n_poze * len(cameras)} imagini")

    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    total_salvate = 0
    total_pierdute = 0

    try:
        for i in range(n_unghiuri):
            unghi = i * pas_grade
            log(f"--- unghi {unghi}° ({i+1}/{n_unghiuri}) ---")

            time.sleep(0.5)
            for cap, _, _ in cameras:
                for _ in range(5):
                    cap.read()

            poze_unghi = 0
            for j in range(n_poze):
                for cap, eticheta, sufix in cameras:
                    frame = None
                    for incercare in range(5):
                        ret, f = cap.read()
                        if ret and f is not None:
                            frame = f
                            break
                        time.sleep(0.05)

                    if frame is None:
                        total_pierdute += 1
                        continue

                    nume = f"{pname}_{timestamp}_{sufix}_a{unghi:03d}_p{j:02d}.jpg"
                    cv2.imwrite(f"{DATASET_DIR}/{nume}", frame)
                    total_salvate += 1
                    poze_unghi += 1

                time.sleep(0.15)

            log(f"  unghi {unghi}: {poze_unghi}/{n_poze * len(cameras)} salvate")

            if pas_grade > 0 and i < n_unghiuri - 1:
                cere_rotire(pas_grade)
                time.sleep(0.5)

    finally:
        release_cameras(cameras)
        log(f"=== ANTRENARE COMPLETA ===")
        log(f"=== Total: {total_salvate} salvate, {total_pierdute} pierdute ===\n")

# ============ ACTIUNE: DETECTIE LIVE ============
def action_detect_live(status):
    pname = piesa_name(status)
    log(f"=== DETECTIE LIVE {pname.upper()} (apasa Q pentru oprire) ===")

    m = load_model_for_piesa(pname)
    if m is None:
        return

    cameras = build_cameras(status)
    if not cameras:
        log("ABANDONEZ: nicio camera activa/disponibila")
        return

    log(f"  Camere active: {len(cameras)}")

    for _, eticheta, _ in cameras:
        cv2.namedWindow(f"{eticheta} - {pname.upper()} LIVE [Q=quit]", cv2.WINDOW_NORMAL)

    frame_count = 0
    last_print = time.time()

    try:
        while True:
            for cap, eticheta, _ in cameras:
                ret, f = cap.read()
                if not ret or f is None:
                    continue
                res = m.predict(f, conf=CONF_THRESHOLD, verbose=False)[0]
                cv2.imshow(f"{eticheta} - {pname.upper()} LIVE [Q=quit]", res.plot())

            frame_count += 1
            if time.time() - last_print > 2.0:
                fps = frame_count / (time.time() - last_print)
                log(f"  FPS ~{fps:.1f}")
                frame_count = 0
                last_print = time.time()

            ping_esp32()

            if cv2.waitKey(1) & 0xFF == ord('q'):
                log("Q apasat -> opresc detectia live")
                break
    finally:
        release_cameras(cameras)
        cv2.destroyAllWindows()
        log(f"=== DETECTIE LIVE {pname.upper()} INCHEIATA ===\n")

# ============ LOOP PRINCIPAL ============
def main():
    log("yolo_worker v3 pornit. ESP32: " + ESP32_URL)
    log("Suport multi-piesa: piesa1, piesa2")
    log("Astept comenzi din UI... (Ctrl+C pentru oprire)")

    while True:
        ping_esp32()
        status = get_status()
        if status is None:
            time.sleep(POLL_INTERVAL)
            continue

        pending = status.get("pending", "none")

        if pending == "antrenare":
            ack()
            action_antrenare(status)
        elif pending == "detect":
            ack()
            action_detect_live(status)
        elif pending == "test_camera":
            ack()
            action_test_camera(status)

        time.sleep(POLL_INTERVAL)

if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        log("Oprit de utilizator")
        cv2.destroyAllWindows()