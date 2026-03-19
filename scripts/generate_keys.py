#!/usr/bin/env python3

import argparse
import csv
import json
import os
import struct
import subprocess
import sys
import base64
from pathlib import Path

try:
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.backends import default_backend
except ImportError:
    print("pip install cryptography")
    sys.exit(1)


NVS_NAMESPACE = "opentag_keys"
KEY_SIZE = 56


def generate_p224_keypair():
    private_key = ec.generate_private_key(ec.SECP224R1(), default_backend())
    public_key = private_key.public_key()

    pub_bytes = public_key.public_bytes(
        serialization.Encoding.X962,
        serialization.PublicFormat.UncompressedPoint,
    )
    x = pub_bytes[1:29]
    y = pub_bytes[29:57]
    priv_bytes = private_key.private_numbers().private_value.to_bytes(28, "big")

    return priv_bytes, x, y


def create_nvs_csv(keys, csv_path):
    with open(csv_path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["key", "type", "encoding", "value"])
        writer.writerow([NVS_NAMESPACE, "namespace", "", ""])
        for i, (_, x, y) in enumerate(keys):
            key_name = f"k{i:03d}"
            pubkey_hex = (x + y).hex()
            writer.writerow([key_name, "data", "hex2bin", pubkey_hex])


def create_openhaystack_json(keys, json_path):
    accessories = []
    for i, (priv, x, y) in enumerate(keys):
        pubkey = x + y
        accessories.append({
            "id": i,
            "name": f"OpenTag-{i:03d}",
            "privateKey": base64.b64encode(priv).decode(),
            "publicKey": base64.b64encode(pubkey).decode(),
            "symmetricKey": "",
            "colorComponents": [0.0, 0.7, 1.0, 1.0],
        })

    with open(json_path, "w") as f:
        json.dump(accessories, f, indent=2)


def create_macless_haystack_json(keys, json_path):
    devices = []
    for i, (priv, x, y) in enumerate(keys):
        devices.append({
            "id": i,
            "name": f"OpenTag-{i:03d}",
            "privateKey": base64.b64encode(priv).decode(),
            "icon": "mappin",
            "colorComponents": [0.0, 0.47, 0.88, 1.0],
            "isActive": True,
            "additionalKeys": [],
        })

    with open(json_path, "w") as f:
        json.dump(devices, f, indent=2)


def build_nvs_partition(csv_path, bin_path, size_hex="0x6000"):
    idf_path = os.environ.get("IDF_PATH", "")
    nvs_tool = os.path.join(idf_path, "components", "nvs_flash", "nvs_partition_generator", "nvs_partition_gen.py")

    if not os.path.exists(nvs_tool):
        for module_name in ["esp_idf_nvs_partition_gen", "nvs_partition_gen"]:
            try:
                result = subprocess.run(
                    [sys.executable, "-m", module_name, "generate", "--help"],
                    capture_output=True,
                )
                if result.returncode == 0:
                    subprocess.run(
                        [sys.executable, "-m", module_name, "generate",
                         str(csv_path), str(bin_path), size_hex],
                        check=True,
                    )
                    return True
            except (subprocess.CalledProcessError, FileNotFoundError):
                continue

        print(f"nvs_partition_gen.py를 찾을 수 없습니다.")
        print(f"  IDF_PATH를 설정하거나 직접 실행하세요:")
        print(f"  python $IDF_PATH/components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py \\")
        print(f"    generate {csv_path} {bin_path} {size_hex}")
        return False

    subprocess.run(
        [sys.executable, nvs_tool, "generate", str(csv_path), str(bin_path), size_hex],
        check=True,
    )
    return True


def main():
    parser = argparse.ArgumentParser(description="OpenTag P-224 키 생성")
    parser.add_argument("--count", type=int, default=100)
    parser.add_argument("--output", type=str, default="keys")
    args = parser.parse_args()

    out_dir = Path(args.output)
    out_dir.mkdir(parents=True, exist_ok=True)

    csv_path = out_dir / "nvs_keys.csv"
    bin_path = out_dir / "nvs_keys.bin"
    json_path = out_dir / "openhaystack_keys.json"
    devices_path = out_dir / "devices.json"

    print(f"P-224 키 {args.count}개 생성 중...")
    keys = [generate_p224_keypair() for _ in range(args.count)]

    create_nvs_csv(keys, csv_path)
    print(f"  NVS CSV:         {csv_path}")

    create_openhaystack_json(keys, json_path)
    print(f"  OpenHaystack:    {json_path}")

    create_macless_haystack_json(keys, devices_path)
    print(f"  macless-haystack: {devices_path}")

    if build_nvs_partition(csv_path, bin_path):
        print(f"  NVS binary:      {bin_path}")
        print()
        print("ESP32에 NVS 플래시:")
        print(f"  esptool.py --port /dev/cu.usbserial-0001 write_flash 0x9000 {bin_path}")
    else:
        print()
        print("NVS 바이너리 생성 후 플래시:")
        print(f"  esptool.py --port /dev/cu.usbserial-0001 write_flash 0x9000 {bin_path}")

    print()
    print(f"macless-haystack에서 {devices_path} import")


if __name__ == "__main__":
    main()
