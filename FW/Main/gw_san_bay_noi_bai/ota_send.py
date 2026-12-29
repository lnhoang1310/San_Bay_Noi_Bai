#!/usr/bin/env python3
"""
Gui lenh OTA cho gateway qua MQTT va theo doi tien trinh.

  1. Build firmware moi (doi APP_FW_VERSION / PROJECT_VER), lay file build/gw_san_bay_noi_bai.bin
  2. Dua file len mot noi gateway tai duoc qua Internet (web server, GitHub Release, ...)
  3. Chay:
       pip install paho-mqtt
       python tools/ota_send.py --bin build/gw_san_bay_noi_bai.bin --url https://.../gw_san_bay_noi_bai.bin --gw ACA7041DFB24

  Tool tu doc phien ban trong file .bin, tinh SHA-256, ky HMAC bang OTA_HMAC_KEY, gui R/cmd/ota
  roi in trang thai R/ota cho den khi xong (success / failed / rejected).

Topic va goi tin: xem component/cloud_manager/ota.h
"""
import argparse, hashlib, hmac, json, struct, sys, time

import paho.mqtt.client as mqtt

# Phai giong app_config.h cua gateway
DEFAULT_BROKER = "broker.hivemq.com"   # MQTT_BROKER_URI khi MQTT_TEST_HIVEMQ = 1
DEFAULT_PORT = 1883
DEFAULT_ROOT = "vatm_noibai_nav"       # MQTT_TOPIC_ROOT
DEFAULT_KEY = "doi-khoa-ota-noibai-2026"  # OTA_HMAC_KEY


def read_app_desc(data: bytes):
    """Doc version / project_name trong esp_app_desc_t (ngay sau header anh + header segment dau)."""
    if len(data) < 256 or data[0] != 0xE9:
        sys.exit("File khong phai firmware ESP32 (.bin cua app, khong phai bootloader / merged)")
    magic = struct.unpack_from("<I", data, 32)[0]
    if magic != 0xABCD5432:
        sys.exit("Khong tim thay thong tin phien ban trong file")
    ver = data[48:80].split(b"\0")[0].decode()
    proj = data[80:112].split(b"\0")[0].decode()
    return ver, proj


def main():
    ap = argparse.ArgumentParser(description="Gui lenh OTA cho gateway Noi Bai qua MQTT")
    ap.add_argument("--bin", required=True, help="file firmware .bin (build/gw_san_bay_noi_bai.bin)")
    ap.add_argument("--url", required=True, help="duong dan gateway tai file (http:// chi khi OTA_ALLOW_HTTP = 1)")
    ap.add_argument("--gw", required=True, help="ma gateway 12 hex, vd ACA7041DFB24")
    ap.add_argument("--id", default=None, help="ma lenh (mac dinh: theo thoi gian)")
    ap.add_argument("--force", action="store_true", help="nap ca khi trung phien ban")
    ap.add_argument("--key", default=DEFAULT_KEY, help="OTA_HMAC_KEY")
    ap.add_argument("--broker", default=DEFAULT_BROKER)
    ap.add_argument("--port", type=int, default=DEFAULT_PORT)
    ap.add_argument("--tls", action="store_true", help="ket noi broker bang TLS")
    ap.add_argument("--user", default=None)
    ap.add_argument("--password", default=None)
    ap.add_argument("--root", default=DEFAULT_ROOT, help="MQTT_TOPIC_ROOT")
    ap.add_argument("--timeout", type=int, default=900, help="cho toi da (giay)")
    a = ap.parse_args()

    data = open(a.bin, "rb").read()
    ver, proj = read_app_desc(data)
    sha = hashlib.sha256(data).hexdigest()
    size = len(data)
    job_id = a.id or time.strftime("%Y%m%d-%H%M%S")
    msg = f"{job_id}|{a.url}|{ver}|{size}|{sha}|{1 if a.force else 0}"
    sig = hmac.new(a.key.encode(), msg.encode(), hashlib.sha256).hexdigest()
    cmd = {"v": 1, "id": job_id, "url": a.url, "ver": ver, "size": size, "sha256": sha, "force": a.force, "sig": sig}

    root = f"{a.root}/{a.gw}"
    print(f"Firmware : {proj} {ver}, {size} byte\nSHA-256  : {sha}\nLenh     : {root}/cmd/ota  id={job_id}")

    done = {"end": False}

    def on_connect(c, u, f, rc, p=None):
        if rc != 0:
            sys.exit(f"Broker tu choi ket noi: {rc}")
        c.subscribe(f"{root}/ota", 1)
        c.publish(f"{root}/cmd/ota", json.dumps(cmd), qos=1, retain=False)
        print("Da gui lenh, cho gateway tra loi...")

    def on_message(c, u, m):
        try:
            s = json.loads(m.payload)
        except Exception:
            return
        if s.get("id") != job_id:
            return  # trang thai cu (retain) cua lenh truoc
        line = f"[{time.strftime('%H:%M:%S')}] {s.get('state'):11} {s.get('pct', 0):3}%  fw dang chay {s.get('fw')}"
        if s.get("err"):
            line += f"  LOI: {s['err']}"
        print(line, flush=True)
        if s.get("state") in ("success", "failed", "rejected"):
            done["end"] = True

    c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"ota-tool-{int(time.time())}")
    if a.user:
        c.username_pw_set(a.user, a.password)
    if a.tls:
        c.tls_set()
    c.on_connect = on_connect
    c.on_message = on_message
    c.connect(a.broker, a.port, keepalive=30)
    c.loop_start()
    t0 = time.time()
    while not done["end"] and time.time() - t0 < a.timeout:
        time.sleep(0.5)
    c.loop_stop()
    if not done["end"]:
        print("Het thoi gian cho (gateway co the dang mat mang)")


if __name__ == "__main__":
    main()
