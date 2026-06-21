"""
config.py - Setari comune pentru toate scripturile laptop
v3 - suport multi-piesa
"""

# ESP32
ESP32_URL = "http://"

# Camere USB 
CAM_SUS_INDEX = 5    # /dev/video5 - Camera Sus
CAM_LAT_INDEX = 3    # /dev/video3 - Camera Laterala
CAM_WARMUP_FRAMES = 5

# Antrenare - Piesa 1 (fix: 8 unghiuri x 25 poze = 200/camera)
ANTRENARE_NR_UNGHIURI_P1 = 8
ANTRENARE_POZE_PER_UNGHI = 25     # comun pentru ambele piese

# Pentru Piesa 2, nr_rotatii vine dinamic de pe ESP32 (0, 2, 4 sau 6)
# Daca 0: o singura sesiune de 25 poze, fara rotire
# Daca N>0: N unghiuri x 25 poze, cu rotire 360/N intre ele

# Detectie - modele per piesa
MODELS = {
    "piesa1": "models/best_piesa1.pt",
    "piesa2": "models/best_piesa2.pt",
    "piesa3": "models/best_piesa3.pt",
}
CONF_THRESHOLD = 0.4

# Foldere
DATASET_DIR = "dataset/raw"
