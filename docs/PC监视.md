# PC 状态监视（pc_agent）

电脑跑一个小脚本，把 CPU / 内存 / 上下行网速等指标通过 UDP 推送到时钟，
时钟在局域网内免服务器直收（端口 **8123**，广播自动发现；也可单播指定时钟 IP）。

## 使用

```bash
# 前提：时钟与电脑在同一 WiFi，时钟已开机并开着"PC监视"App
pip install psutil psutil 已够（Python 3.8+）

python pc_monitor.py              # 广播模式：自动找到时钟
python pc_monitor.py 192.168.1.50 # 广播被路由器/防火墙拦时：单播到时钟 IP
python pc_monitor.py 192.168.1.50 5   # 追加参数 = 推送间隔秒数
```

Windows 可直接双击 `启动PC监视.bat`。

## 排障

1. `zizijiance.bat`（= `offline_test.py`）：本机自检，确认电脑和时钟在同一网段、UDP 通。
   判读：跑起来后看时钟串口有没有 `第1包 from 192.168.x.x`。
2. `zhenduan.bat`（= `diagnose_pc.py`）：双向探针（PC→时钟 8123，时钟→PC 8124 信标），
   分清是"发不到"还是"回不来"。
3. 脚本里的 `192.168.3.x` 是作者家里的示例网段，**换成你自己的**（或直接传单播 IP）。
4. Windows 防火墙首次弹窗务必允许（专用网络）。
