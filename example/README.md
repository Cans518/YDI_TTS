# 多语言协议与串口示例

整个 `example/` 可单独复制使用。C 和 C++ 只实现协议层，Python 提供真实串口客户端和命令行示例。

```text
example/
├── c/
│   ├── ydi_tts_protocol.h     C99 协议层，使用调用方缓冲区，零动态内存分配
│   └── main.c                 组帧、控制标签及分片响应的内存自检
├── cpp/
│   ├── ydi_tts_protocol.hpp   C++17 单头文件协议层
│   └── main.cpp               注入收发回调，在内存中回环并自检
└── python/
    ├── ydi_tts.py             GBK 编码、协议解析和 pyserial 客户端
    ├── demo.py                串口命令行示例
    ├── test_protocol.py       协议及假串口测试
    └── requirements.txt       串口依赖
```

以下命令在 `example/` 目录运行。

## C 和 C++

在 VS 2022 的 x64 Native Tools Command Prompt 中编译并运行。

```bat
cl /nologo /TC /std:c11 /utf-8 /W4 /WX c\main.c /Fo:ydi-c.obj /Fe:ydi-c.exe
ydi-c.exe
cl /nologo /TP /std:c++17 /EHsc /utf-8 /W4 /WX cpp\main.cpp /Fo:ydi-cpp.obj /Fe:ydi-cpp.exe
ydi-cpp.exe
```

在 Linux 或装有 GCC 的 WSL 中运行。

```sh
gcc -std=c99 -Wall -Wextra -Werror c/main.c -o /tmp/ydi-c
/tmp/ydi-c
g++ -std=c++17 -Wall -Wextra -Werror cpp/main.cpp -o /tmp/ydi-cpp
/tmp/ydi-cpp
```

移植时，将已经编码的 GBK 文本或控制标签交给组帧函数。每次请求使用一个新的响应解析状态，按收到的顺序喂入字节，直到返回确认、拒绝或配置结果。串口层使用 `115200 / 8N1`，关闭流控。下一帧距上一次写入或成功响应至少 35 ms。普通命令等待 1000 ms，读取配置等待 2000 ms，播报等待 `3000 + ceil(GBK 字节数 × 6000 / 语速)` ms，均从写入开始计时。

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
