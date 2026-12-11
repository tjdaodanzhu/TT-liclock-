# -*- coding: utf-8 -*-
# 离线自检：在"电脑已连上墨水屏所在 WiFi(192.168.3.x)"的状态下运行
# 双击 自检测.bat 即可，结果写入同目录 offline_test_result.txt，切回原网络后把文件内容发给助手
import json
import socket
import subprocess
import sys
import time
from datetime import datetime

CLOCK_IP = "192.168.3.13"
PORT = 8123
LOG = "offline_test_result.txt"

lines = []

def log(s):
    line = "[%s] %s" % (datetime.now().strftime("%H:%M:%S"), s)
    lines.append(line)
    print(line, flush=True)

def save():
    with open(LOG, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

def main():
    log("=== PC监视离线自检开始 ===")

    # 1) 本机 IPv4：必须能看到 192.168.3.x 才算连对网络
    try:
        import psutil
        addrs = []
        for nic, addr_list in psutil.net_if_addrs().items():
            for a in addr_list:
                if a.family == socket.AF_INET and not a.address.startswith("127."):
                    addrs.append("%s=%s" % (nic, a.address))
        log("本机IPv4: " + (", ".join(addrs) if addrs else "无"))
        if not any(a.startswith("192.168.3.") for a in [x.split("=")[1] for x in addrs]):
            log("!! 警告: 本机没有 192.168.3.x 地址，说明没连到墨水屏的WiFi，本次结果无效")
    except Exception as e:
        log("psutil 读取网卡失败: %s（不影响发包，继续）" % e)

    # 2) ping 时钟
    try:
        r = subprocess.run(["ping", "-n", "3", CLOCK_IP], capture_output=True, text=True, timeout=20)
        ok = "TTL=" in r.stdout
        log("ping %s: %s" % (CLOCK_IP, "通" if ok else "不通"))
    except Exception as e:
        log("ping 失败: %s" % e)

    # 3) 单播 10 包 + 广播 2 包（固件串口应打 第1包 from ...）
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    for i in range(12):
        p = json.dumps({"cpu": 30 + i, "ct": 55, "ram": 60, "ru": 18.9, "rt": 31.5,
                        "gpu": 40, "gt": 61, "gu": 3.2, "gtot": 8.0,
                        "up": 12.3, "dn": 456.7, "top": "offline_test", "host": "TEST"}).encode()
        if i < 2:
            try:
                s.sendto(p, ("255.255.255.255", PORT))
            except Exception as e:
                log("广播失败: %s" % e)
        s.sendto(p, (CLOCK_IP, PORT))
        log("已发包 %d/12 (单播%s)" % (i + 1, "+广播" if i < 2 else ""))
        time.sleep(1.0)
    s.close()

    log("=== 结束。判读：时钟串口出现 '第1包 from 192.168.3.x' 或 屏幕出数据 = 链路通 ===")
    save()
    print("结果已写入 %s" % LOG)

if __name__ == "__main__":
    main()
    try:
        input("按回车退出...")
    except EOFError:
        pass
