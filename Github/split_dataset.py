"""
split_dataset.py - Imparte dataset YOLO in train/valid/test (80/15/5)
"""

import os
import random
import shutil

# CONFIG
BASE_DIR = os.path.expanduser("~/licenta/dataset_roboflow")
TRAIN_RATIO = 0.80
VALID_RATIO = 0.15
TEST_RATIO  = 0.05
SEED = 42

random.seed(SEED)

src_images = os.path.join(BASE_DIR, "train", "images")
src_labels = os.path.join(BASE_DIR, "train", "labels")

# verificare
if not os.path.exists(src_images):
    print(f"EROARE: nu exista {src_images}")
    exit(1)

# lista imagini
all_images = sorted([f for f in os.listdir(src_images)
                     if f.lower().endswith(('.jpg', '.jpeg', '.png'))])
total = len(all_images)
print(f"Total imagini: {total}")

# amesteca random (deterministic cu seed)
random.shuffle(all_images)

n_valid = int(total * VALID_RATIO)
n_test  = int(total * TEST_RATIO)
n_train = total - n_valid - n_test

train_imgs = all_images[:n_train]
valid_imgs = all_images[n_train:n_train+n_valid]
test_imgs  = all_images[n_train+n_valid:]

print(f"Train: {len(train_imgs)} ({len(train_imgs)/total*100:.1f}%)")
print(f"Valid: {len(valid_imgs)} ({len(valid_imgs)/total*100:.1f}%)")
print(f"Test:  {len(test_imgs)} ({len(test_imgs)/total*100:.1f}%)")

# creare foldere destinatie
for split in ["valid", "test"]:
    os.makedirs(os.path.join(BASE_DIR, split, "images"), exist_ok=True)
    os.makedirs(os.path.join(BASE_DIR, split, "labels"), exist_ok=True)

# mutare fisiere
def move_pair(img_name, dst_split):
    name_no_ext = os.path.splitext(img_name)[0]
    label_name = name_no_ext + ".txt"

    # imagine
    src_img = os.path.join(src_images, img_name)
    dst_img = os.path.join(BASE_DIR, dst_split, "images", img_name)
    shutil.move(src_img, dst_img)

    # label (poate lipsi pentru poze fara adnotare - background samples)
    src_lbl = os.path.join(src_labels, label_name)
    if os.path.exists(src_lbl):
        dst_lbl = os.path.join(BASE_DIR, dst_split, "labels", label_name)
        shutil.move(src_lbl, dst_lbl)

print("\nMut imagini valid...")
for img in valid_imgs:
    move_pair(img, "valid")

print("Mut imagini test...")
for img in test_imgs:
    move_pair(img, "test")

# verificare finala
print("\n=== REZULTAT FINAL ===")
for split in ["train", "valid", "test"]:
    n_img = len(os.listdir(os.path.join(BASE_DIR, split, "images")))
    n_lbl = len(os.listdir(os.path.join(BASE_DIR, split, "labels")))
    print(f"  {split}: {n_img} images, {n_lbl} labels")

# update data.yaml
yaml_path = os.path.join(BASE_DIR, "data.yaml")
with open(yaml_path, "r") as f:
    content = f.read()

# inlocuieste caile (Roboflow le pune relative)
new_content = """train: ../train/images
val: ../valid/images
test: ../test/images

nc: 3
names: ['Muscatura', 'OK', 'Zgarietura']
"""

with open(yaml_path, "w") as f:
    f.write(new_content)

print(f"\ndata.yaml actualizat")
print("Gata. Poti rula `python train_yolo.py`")