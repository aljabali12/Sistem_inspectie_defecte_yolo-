# Sistem automat de inspecție vizuală a defectelor

Sistem experimental care verifică automat dacă o piesă industrială prezintă defecte de suprafață. O platformă rotativă întoarce piesa în fața a două camere, imaginile sunt analizate cu modele YOLOv8, iar sistemul decide dacă piesa este bună sau defectă și ce tip de defect are.


## Cum funcționează

Arhitectura este distribuită pe două componente:

- Un **ESP32** servește o interfață web și controlează un motor de curent continuu cu encoder, care rotește platforma. Tot aici se reține piesa activă și configurările.
- Un **laptop** rulează inferența YOLOv8 pe imaginile capturate de la camerele USB. Comunicarea cu ESP32 se face prin cereri HTTP (polling pe endpoint-ul `/status`).

Sistemul este modular: fiecare piesă are propriul model de detecție, antrenat separat. Adăugarea unei piese noi nu necesită rescrierea arhitecturii, ci doar antrenarea unui model nou și activarea paginii corespunzătoare.

## Componente hardware

- Placă de dezvoltare ESP32 (cu WiFi integrat)
- Motor de curent continuu JGB37-520B cu encoder Hall
- Driver de motor L298N
- Două camere USB Logitech C505
- Acumulator 12V (configurație 18650, 3S5P)
- Structură imprimată 3D din PETG negru (QIDI X-Plus 4)

## Structura proiectului

```
firmware-esp32/
    sketch_esp32.ino        Firmware ESP32: server web + control motor + encoder
laptop-python/
    config.py               Setări comune (IP ESP32, indecși camere, căi modele)
    yolo_worker.py          Worker care primește comenzi de la ESP32 și rulează inferența
    split_dataset.py        Împarte un dataset YOLO în train/valid/test
    train_yolo.py           Antrenare model Piesa 1
    train_yolo_piesa2.py    Antrenare model Piesa 2
    train_yolo_piesa3.py    Antrenare model Piesa 3
README.md
requirements.txt
.gitignore
```

## Firmware ESP32

Codul include trei pagini principale servite din browser:

- pagina principală, cu butoane pentru Piesa 1, Piesa 2 și Piesa 3
- pagina de operațiuni a fiecărei piese (detecție, antrenare, rotire, configurări)
- pagina de configurare a fiecărei piese (grade de rotație, impulsuri target și de frânare, selecția camerelor, număr de rotații)

Tot codul HTML este inclus direct în firmware, deci nu este nevoie de un server de fișiere separat. Starea sistemului este păstrată în memoria RAM și revine la valorile implicite la repornire.

Înainte de a încărca sketch-ul, completează datele rețelei în zona de configurare:

```cpp
const char* WIFI_SSID = "WIFI";    // numele rețelei (hotspot)
const char* WIFI_PASS = "parola";  // parola rețelei
```

Calibrarea motorului folosită în acest proiect: 167 de impulsuri corespund unei rotiri de 180 de grade, frânarea pornește la 135 de impulsuri.

## Partea Python (laptop)

Recomandat să rulezi într-un mediu virtual cu suport CUDA pentru placa video.

```bash
python3 -m venv venv
source venv/bin/activate
pip install -r requirements.txt
```

Pași tipici de lucru:

1. Capturarea imaginilor se face din interfața web, prin butonul de antrenare, cu `yolo_worker.py` pornit pe laptop.
2. Imaginile se adnotează în Roboflow și se exportă în format YOLOv8.
3. `split_dataset.py` împarte setul în train, valid și test.
4. `train_yolo.py` (sau varianta pe piesă) antrenează modelul.
5. Modelul rezultat se copiază în `models/` și se referă din `config.py`.

Pornirea worker-ului:

```bash
python3 yolo_worker.py
```

Worker-ul așteaptă comenzi din interfața web și execută acțiunea cerută: capturare pentru antrenare, detecție live sau test cameră.

## Modele antrenate


Rezultatele obținute pentru cele trei modele:

| Model   | Clase                        | mAP50 | mAP50-95 |
|---------|------------------------------|-------|----------|
| Piesa 1 | Ok, Zgârietură, Mușcătură     | 0.995 | 0.947    |
| Piesa 2 | Ok, Zgârietură, Bavură        | 0.979 | 0.923    |
| Piesa 3 | Ok, Zgârietură, Gaură         | 0.992 | 0.976    |

## Licență

Cod realizat în scop educațional, ca parte a unei lucrări de licență.
