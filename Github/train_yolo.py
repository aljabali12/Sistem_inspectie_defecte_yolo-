"""
train_yolo.py - Antrenare YOLOv8 pentru detectie defecte piesa 1
==================================================================
Ruleaza DUPA ce ai exportat dataset adnotat din Roboflow.

Pornire: python train_yolo.py
"""

from ultralytics import YOLO
import torch

# ============ CONFIG ANTRENARE ============
DATA_YAML  = "dataset_roboflow/data.yaml"  # <-- ajusteaza calea
MODEL_BASE = "yolov8n.pt"                  # nano = rapid
EPOCHS     = 100
IMGSZ      = 640
BATCH      = 16

def main():
    print("=" * 60)
    print(" ANTRENARE YOLOv8 - Detectie Defecte Piesa 1")
    print("=" * 60)

    # verificare GPU
    if torch.cuda.is_available():
        print(f"GPU: {torch.cuda.get_device_name(0)}")
        device = 0
    else:
        print("ATENTIE: nu vad GPU, folosesc CPU (LENT)")
        device = "cpu"

    print(f"Dataset:    {DATA_YAML}")
    print(f"Model baza: {MODEL_BASE}")
    print(f"Epoci:      {EPOCHS}")
    print(f"Imgsz:      {IMGSZ}")
    print(f"Batch:      {BATCH}")
    print("=" * 60)
    input("Apasa ENTER pentru start (Ctrl+C anuleaza)...")

    model = YOLO(MODEL_BASE)
    results = model.train(
        data    = DATA_YAML,
        epochs  = EPOCHS,
        imgsz   = IMGSZ,
        batch   = BATCH,
        device  = device,
        patience= 30,
        save    = True,
        plots   = True,
    )

    print("\n" + "=" * 60)
    print(" ANTRENARE COMPLETA")
    print("=" * 60)
    print("Model salvat in: runs/detect/train/weights/best.pt")
    print("Copiaza calea in config.py -> MODEL_PATH")

if __name__ == "__main__":
    main()