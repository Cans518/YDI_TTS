"""Command-line example for the YDI TTS serial module."""

import argparse
import sys

from ydi_tts import YdiTtsClient, encode_text, list_ports


def bounded_int(low, high):
    def parse(value):
        number = int(value)
        if not low <= number <= high:
            raise argparse.ArgumentTypeError(f'请输入 {low} 到 {high} 的整数。')
        return number

    return parse


def main(argv=None):
    parser = argparse.ArgumentParser(description='通过串口控制 YDI 语音模块。')
    parser.add_argument('--list', action='store_true', help='列出可用串口')
    parser.add_argument('--port', help='串口名称，如 COM3 或 /dev/ttyUSB0')
    parser.add_argument('--test', action='store_true', help='发送状态查询并等待确认')
    parser.add_argument('--read-config', action='store_true', help='回读模块的当前配置')
    parser.add_argument('--volume', type=bounded_int(0, 10), help='音量（0..10，取最近档）')
    parser.add_argument('--speed', type=bounded_int(1, 30), help='语速（1..30，取最近档）')
    parser.add_argument('--pitch', type=bounded_int(1, 10), help='音调（1..10）')
    parser.add_argument('--voice', type=bounded_int(0, 255), help='音色 ID（0..255）')
    parser.add_argument('--text', help='要播报的文本（最多 500 个 GBK 字节）')
    args = parser.parse_args(argv)

    has_operation = args.test or args.read_config or any(
        value is not None for value in (args.volume, args.speed, args.pitch, args.voice, args.text)
    )
    if has_operation and not args.port:
        parser.error('串口操作需要 --port。')
    if not has_operation and not args.list:
        parser.error('请指定 --list 或至少一项串口操作。')

    try:
        if args.text is not None:
            encode_text(args.text)
        if args.list:
            ports = list_ports()
            for port in ports:
                print(f'{port.device}\t{port.description}')
            if not ports:
                print('未发现可用串口。')
        if has_operation:
            with YdiTtsClient(args.port) as client:
                if args.test:
                    client.test_connection()
                    print('模块已确认连接。')
                if args.volume is not None:
                    print(f'音量已设置为 {client.set_volume(args.volume)}。')
                if args.speed is not None:
                    print(f'语速已设置为 {client.set_speed(args.speed)}。')
                if args.pitch is not None and args.voice is not None:
                    client.set_sound(args.pitch, args.voice)
                    print(f'音调已设置为 {args.pitch}，音色 ID 已设置为 {args.voice}。')
                elif args.pitch is not None:
                    client.set_pitch(args.pitch)
                    print(f'音调已设置为 {args.pitch}。')
                elif args.voice is not None:
                    client.set_voice(args.voice)
                    print(f'音色 ID 已设置为 {args.voice}。')
                if args.read_config:
                    config = client.read_configuration()
                    print(f'音量 {config.volume}，语速 {config.speed}，音调 {config.pitch}，音色 ID {config.voice_id}。')
                if args.text is not None:
                    client.speak(args.text)
                    print('模块已确认播报指令。')
    except (OSError, RuntimeError, ValueError) as exc:
        print(str(exc), file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
