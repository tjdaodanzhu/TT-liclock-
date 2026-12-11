data/ 目录 = "Upload Filesystem Image" 上传到 LittleFS(960KB 分区)的全部内容。

⚠ 上传镜像会整区覆盖：设备上的 config.json、天气缓存 weather.bin、课表 timetable.json
  都会被替换！所以本目录必须保留 config.json（第一次上传后，以后改 WiFi 也要先同步
  到这里）；给 2.9 寸传镜像前，先把它在设备上的 timetable.json 拷回来覆盖本目录样例。

文件说明：
  config.json     WiFi(p6=SSID p7=密码)、天气坐标(p1=经度,纬度)。先填 p6/p7 再上传！
  timetable.json  课表页数据 —— 与 2.9 寸版通用同一份文件（slots/courses/
                  termStart/weeks，支持单双周、连堂，样例见 tools/timetable.example.json）
                  日常改课表无需重传镜像：C 长按 3s 进上传模式，网页里选 timetable.json
  photos/*.BMP    照片页（用 tools/photo2bmp.py 转 1bit，400x300，≤20 张，≤900KB 总量）
                  日常加图无需重传镜像：设备上 C 长按 3s 进"上传模式"，
                  浏览器打开屏幕上的网址即可传（WiFi 连不上自动开热点 LiClock420）
