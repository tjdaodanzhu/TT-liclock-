# -*- coding: utf-8 -*-
# ============================================================================
#  pc_monitor.py —— LiClock "PC监视" 电脑端推送脚本（2026-11-12）
#
#  每 2 秒采集 CPU / 内存 / GPU(nvidia-smi) / 网速 / 最高CPU进程，
#  打包 JSON 用 UDP 广播到 8123 端口，墨水屏端 App（PC监视）监听接收。
#
#  依赖：pip install psutil      （GPU 部分自动检测 nvidia-smi，没有就跳过）
#  用法：
#    python pc_monitor.py                 # 默认 UDP 广播，免配 IP（推荐）
#    python pc_monitor.py 192.168.1.50    # 广播被路由器/防火墙拦时，单播到时钟IP
#    python pc_monitor.py 192.168.1.50 5  # 追加参数 = 推送间隔秒数
#
#  开机自启：Win+R 输入 shell:startup，把"启动PC监视.bat"的快捷方式放进去。
# ============================================================================
import json
import os
import shutil
import socket
import subprocess
import sys
import time

try:
    import psutil
except ImportError:
    print("缺少 psutil，请先执行:  pip install psutil")
    sys.exit(1)

TARGET = sys.argv[1] if len(sys.argv) > 1 else "255.255.255.255"  # 广播地址
PORT = 8123
INTERVAL = float(sys.argv[2]) if len(sys.argv) > 2 else 2.0
HOST = os.environ.get("COMPUTERNAME", "PC")[:18]

# ---------------------------------------------------------------- GPU 采集


def gpu_info():
    exe = shutil.which("nvidia-smi")
    if not exe:
        return {}
    try:
        out = subprocess.check_output(
            [exe, "--query-gpu=utilization.gpu,memory.used,memory.total,temperature.gpu",
             "--format=csv,noheader,nounits"],
            timeout=3, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        ).decode(errors="ignore").strip().splitlines()[0]
        util, mem_used, mem_total, temp = [x.strip() for x in out.split(",")]
        return {
            "gpu": float(util),
            "gu": round(float(mem_used) / 1024.0, 1),
            "gtot": round(float(mem_total) / 1024.0, 1),
            "gt": float(temp),
        }
    except Exception:
        return {}


def cpu_temp():
    """psutil 在多数 Windows 机器拿不到 CPU 温度，拿不到就返回 0（屏上隐藏该项）。"""
    try:
        st = psutil.sensors_temperatures() or {}
        for entries in st.values():
            for e in entries:
                if e.current and 0 < e.current < 120:
                    return round(e.current, 1)
    except Exception:
        pass
    return 0

# ---------------------------------------------------------------- 进程表刷新


def refresh_proc_table():
    table = {}
    for p in psutil.process_iter(["pid"]):
        try:
            table[p.pid] = p
            p.cpu_percent(None)  # 预热基线
        except Exception:
            pass
    return table


def top_process(procs):
    best_name, best_val = "", -1.0
    for pid, p in procs.items():
        try:
            v = p.cpu_percent(None)
            if v > best_val:
                best_val, best_name = v, p.name()
        except (psutil.NoSuchProcess, psutil.AccessDenied):
            continue
    if best_name.endswith(".exe"):
        best_name = best_name[:-4]
    return best_name[:12]

# ---------------------------------------------------------------- 主循环


def main():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    unicast = TARGET != "255.255.255.255"

    psutil.cpu_percent(None)                 # 预热
    procs = refresh_proc_table()
    last_net = psutil.net_io_counters()
    last_t = time.time()
    last_procs_t = last_t

    print("PC监视推送中 -> %s:%d  间隔%.1fs  (Ctrl+C 退出)" % (TARGET, PORT, INTERVAL))
    while True:
        time.sleep(INTERVAL)
        now = time.time()
        dt = max(now - last_t, 1e-3)
        net = psutil.net_io_counters()
        up = (net.bytes_sent - last_net.bytes_sent) / dt / 1024.0
        dn = (net.bytes_recv - last_net.bytes_recv) / dt / 1024.0
        last_net, last_t = net, now

        if now - last_procs_t > 60:          # 进程表每分钟重建一次
            procs = refresh_proc_table()
            last_procs_t = now

        vm = psutil.virtual_memory()
        payload = {
            "cpu": round(psutil.cpu_percent(None), 1),
            "ct": cpu_temp(),
            "ram": round(vm.percent, 1),
            "ru": round(vm.used / 2**30, 1),
            "rt": round(vm.total / 2**30, 1),
            "up": round(up, 1),
            "dn": round(dn, 1),
            "top": top_process(procs),
            "host": HOST,
        }
        payload.update(gpu_info())

        try:
            if unicast:
                sock.sendto(json.dumps(payload).encode("utf-8"), (TARGET, PORT))
            else:
                # 广播 + 定向子网广播双发，穿透大部分家用路由的隔离策略
                sock.sendto(json.dumps(payload).encode("utf-8"), ("<broadcast>", PORT))
        except Exception as ex:
            print("发送失败:", ex)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("已退出")
