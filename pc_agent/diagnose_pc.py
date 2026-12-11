# -*- coding: utf-8 -*-
# 双向探针取证（电脑端）：在电脑已连时钟 WiFi(192.168.3.x) 状态下运行
# 干三件事：1) 监听 :8124 收时钟信标  2) 每秒向时钟 :8123 发一包数据
#           3) 全程写 diagnose_result.txt，跑完贴给助手
import json
import socket
import sys
import time
from datetime import datetime

CLOCK_IP = "192.168.3.13"
DATA_PORT = 8123      # 发给时钟
BEACON_PORT = 8124    # 收时钟信标
DURATION = 90         # 秒
LOG = "diagnose_result.txt"

lines = []

def log(s):
    line = "[%s] %s" % (datetime.now().strftime("%H:%M:%S"), s)
    lines.append(line)
    print(line, flush=True)

def save():
    with open(LOG, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

def main():
    log("=== 双向探针开始 (%d s) ===" % DURATION)
    rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    rx.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    rx.bind(("0.0.0.0", BEACON_PORT))
    rx.settimeout(0.2)
    tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    sent = 0
    beacons = 0
    srcs = set()
    t0 = time.time()
    while time.time() - t0 < DURATION:
        # 收信标
        try:
            while True:
                data, addr = rx.recvfrom(256)
                beacons += 1
                srcs.add(addr[0])
                log("<< 信标 from %s : %s" % (addr[0], data.decode("ascii", "replace")))
        except socket.timeout:
            pass
        except OSError:
            pass
        # 发数据包
        p = json.dumps({"cpu": 30 + sent % 30, "ct": 55, "ram": 60, "ru": 18.9,
                        "rt": 31.5, "gpu": 40, "gt": 61, "gu": 3.2, "gtot": 8.0,
                        "up": 12.3, "dn": 456.7, "top": "probe", "host": "DIAG"}).encode()
        tx.sendto(p, (CLOCK_IP, DATA_PORT))
        sent += 1
        if sent % 10 == 0:
            log("已发 %d 包, 收信标 %d 个" % (sent, beacons))
            save()
        time.sleep(1.0)

    tx.close(); rx.close()
    log("=== 结束: 发送 %d 包 / 收到信标 %d 个 / 信标来源 %s ==="
        % (sent, beacons, ",".join(srcs) if srcs else "无"))
    log("判读: 收到信标=时钟→电脑通; 时钟串口 RAW 计数涨=电脑→时钟通; 两个都中而屏不动=固件显示问题")
    save()
    print("结果已写入 %s" % LOG)

if __name__ == "__main__":
    main()
    try:
        input("按回车退出...")
    except EOFError:
        pass
