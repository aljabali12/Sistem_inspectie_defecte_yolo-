"""
train_yolo_piesa2.py - Antrenare YOLOv8 pentru Piesa 2
Detectie defecte: Bavura, Ok, Zgarietura
"""

from ultralytics import YOLO
import torch
import os

# ============ CONFIG ============
DATA_YAML  = os.path.expanduser("~/licenta/dataset_roboflow_piesa2/data.yaml")
MODEL_BASE = "yolov8n.pt"
EPOCHS     = 100
IMGSZ      = 640
BATCH      = 16
PROJECT    = os.path.expanduser("~/licenta/runs/detect")
NAME       = "piesa2"

def main():
    print("=" * 60)
    print(" ANTRENARE YOLOv8 - Piesa 2 (Detectie Defecte)")
    print("=" * 60)

    if torch.cuda.is_available():
        print(f"GPU: {torch.cuda.get_device_name(0)}")
        device = 0
    else:
        print("ATENTIE: fara GPU, antrenare LENTA pe CPU")
        device = "cpu"

    print(f"Dataset:    {DATA_YAML}")
    print(f"Model baza: {MODEL_BASE}")
    print(f"Epoci:      {EPOCHS}")
    print(f"Batch:      {BATCH}")
    print(f"Output:     {PROJECT}/{NAME}/weights/best.pt")
    print("=" * 60)
    input("Apasa ENTER pentru start (Ctrl+C anuleaza)...")

    model = YOLO(MODEL_BASE)
    results = model.train(
        data     = DATA_YAML,
        epochs   = EPOCHS,
        imgsz    = IMGSZ,
        batch    = BATCH,
        device   = device,
        patience = 30,
        save     = True,
        plots    = True,
        project  = PROJECT,
        name     = NAME,
        exist_ok = True,
    )

    print("\n" + "=" * 60)
    print(" ANTRENARE COMPLETA")
    print("=" * 60)
    print(f"Model salvat la: {PROJECT}/{NAME}/weights/best.pt")
    print("Acum copiaza in ~/licenta/models/best_piesa2.pt")

if __name__ == "__main__":
    main()