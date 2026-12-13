# 多语言协议与串口示例

整个 `example/` 可单独复制使用。C 和 C++ 各提供脱离硬件的协议层、内存自检，以及独立的 Windows 和 Linux 串口示例。Python 提供协议函数、pyserial 客户端和命令行示例。

```text
example/
├── c/
│   ├── ydi_tts_protocol.h     纯 C99 协议层，使用调用方缓冲区
│   ├── main.c                 纯内存协议自检
│   ├── demo_windows.c         Windows 串口示例（Win32 API）
│   └── demo_linux.c           Linux 串口示例（termios）
├── cpp/
│   ├── ydi_tts_protocol.hpp   纯 C++17 单头文件协议层
│   ├── main.cpp               纯内存回环和协议自检
│   ├── demo_windows.cpp       Windows 串口示例（Win32 API）
│   └── demo_linux.cpp         Linux 串口示例（termios）
└── python/
    ├── ydi_tts.py             GBK 编码、协议解析和 pyserial 客户端
    ├── demo.py                串口命令行示例
    ├── test_protocol.py       协议及假串口测试
    └── requirements.txt       串口依赖
```

## 如何引入驱动到你的工程

- **C / 单片机**　复制协议头文件到工程，在 C99 源文件中加上 `#include "ydi_tts_protocol.h"`。用调用方缓冲区和 `ydi_text_frame` 组帧，通过 UART 或串口发送，再把收到的字节交给 `ydi_response_feed`。协议层使用标准 C 库，无动态内存分配。见 [ydi_tts_protocol.h](c/ydi_tts_protocol.h)。
- **C++**　复制协议头文件到工程，加上 `#include "ydi_tts_protocol.hpp"` 并启用 C++17。用 `ydi::text_frame` 组帧，将串口读取的字节分批交给 `ydi::ResponseParser`。见 [ydi_tts_protocol.hpp](cpp/ydi_tts_protocol.hpp)。
- **Windows / Linux**　复制对应平台的 `demo_windows` 或 `demo_linux` 源文件与同目录的协议头文件。可直接运行示例，也可参考其中的端口配置、收发循环与文本编码接入自己的工程。
- **Python**　复制 `ydi_tts.py`。连接真实串口时用 `python -m pip install -r python/requirements.txt` 安装 pyserial，然后导入 `YdiTtsClient`。见 [驱动](python/ydi_tts.py) 和 [命令行示例](python/demo.py)。

移植时，将已经编码的 GBK 文本或控制标签交给组帧函数。每次请求使用一个新的响应解析状态，按收到的顺序喂入字节，直到返回确认、拒绝或配置结果。串口层使用 `115200 / 8N1`，关闭流控。下一帧距上一次写入或成功响应至少 35 ms。普通命令等待 1000 ms，读取配置等待 2000 ms，播报等待 `3000 + ceil(GBK 字节数 × 6000 / 语速)` ms，均从写入开始计时。

以下命令在 `example/` 目录运行。

## 纯协议层（脱离硬件）

在 VS 2022 的 x64 Native Tools Command Prompt 中编译并运行内存自检。

```bat
cl /nologo /TC /std:c11 /utf-8 /W4 /WX c\main.c /Fo:ydi-c.obj /Fe:ydi-c.exe
ydi-c.exe
cl /nologo /TP /std:c++17 /EHsc /utf-8 /W4 /WX cpp\main.cpp /Fo:ydi-cpp.obj /Fe:ydi-cpp.exe
ydi-cpp.exe
```

在 Linux 上使用 GCC 编译并运行。

```sh
gcc -std=c99 -Wall -Wextra -Werror c/main.c -o /tmp/ydi-c
/tmp/ydi-c
g++ -std=c++17 -Wall -Wextra -Werror cpp/main.cpp -o /tmp/ydi-cpp
/tmp/ydi-cpp
```

## OS 串口层示例（Windows / Linux）

四个示例都接受 `<port> [text]`。省略文本时播报「你好，长风语音模块测试。」。示例依次查询状态、读取并打印配置、用 `[v6]` 设置音量，再按回读语速计算播报超时并等待确认。使用 `--help` 查看用法。

### Windows

在 VS 2022 的 x64 Native Tools Command Prompt 中编译。

```bat
cl /nologo /TC /std:c11 /utf-8 /W4 /WX c\demo_windows.c /Fo:ydi-c-windows.obj /Fe:ydi-c-windows.exe
cl /nologo /TP /std:c++17 /EHsc /utf-8 /W4 /WX cpp\demo_windows.cpp /Fo:ydi-cpp-windows.obj /Fe:ydi-cpp-windows.exe
```

也可用 MinGW 编译。

```bat
gcc -std=c99 -Wall -Wextra -Werror c\demo_windows.c -o ydi-c-windows.exe -lshell32
g++ -std=c++17 -Wall -Wextra -Werror cpp\demo_windows.cpp -o ydi-cpp-windows.exe -lshell32
```

将端口名换成实际串口。示例接受 `COM3`、`COM12` 和 `\\.\COM12` 这样的写法。

```bat
.\ydi-c-windows.exe COM3
.\ydi-cpp-windows.exe COM12 "你好，串口测试。"
```

### Linux

使用 GCC 编译并运行。也可以将 `gcc` 和 `g++` 分别换成 `clang` 和 `clang++`。请将 `/dev/ttyUSB0` 替换成具备读写权限的实际设备路径，自定义文本使用 UTF-8。

```sh
gcc -std=c99 -Wall -Wextra -Werror c/demo_linux.c -o /tmp/ydi-c-linux
g++ -std=c++17 -Wall -Wextra -Werror cpp/demo_linux.cpp -o /tmp/ydi-cpp-linux
/tmp/ydi-c-linux /dev/ttyUSB0
/tmp/ydi-cpp-linux /dev/ttyUSB0 "你好，串口测试。"
```

## Python

```sh
python -m pip install -r python/requirements.txt
python python/demo.py --list
python python/demo.py --port COM3 --test --read-config
python python/demo.py --port COM3 --volume 6 --speed 12 --pitch 8 --voice 56 --text "你好，欢迎使用语音模块。"
python -m unittest discover -s python -v
```

将 `COM3` 替换为实际端口，例如 Linux 的 `/dev/ttyUSB0`。只有枚举串口和打开真实串口时才需要安装 pyserial。

音量 `0..10` 和语速 `1..30` 会取最近的协议档位，距离相同时取较低档。音调 `1..10`、音色 ID `0..255` 可直接设置，同时指定则在一帧内按 `[t<pitch>][m<voice_id>]` 发送。内置音色 ID 为 `3、51、52、53、54、55、56、57`，默认 `56`。

播报超时根据 GBK 字节数和客户端最近确认的语速计算。客户端初始采用默认语速 `6`，模块当前语速未知时可带上 `--read-config`，CLI 会在播报前用回读值同步。Python API 可用 `with YdiTtsClient(port) as client:` 自动关闭串口。
