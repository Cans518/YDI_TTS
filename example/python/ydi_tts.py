"""YDI TTS protocol and synchronous serial client."""

from dataclasses import dataclass
from enum import Enum, auto
import time


BAUD_RATE = 115200
MAX_TEXT_BYTES = 500
FRAME_GAP_MS = 35
NORMAL_TIMEOUT_MS = 1000
CONFIG_TIMEOUT_MS = 2000
VOLUME_VALUES = (2, 4, 6, 8, 10)
SPEED_VALUES = (6, 12, 18, 24, 30)
PITCH_VALUES = (2, 4, 6, 8, 10)
VOICE_IDS = (3, 51, 52, 53, 54, 55, 56, 57)
DEFAULT_VOICE_ID = VOICE_IDS[6]
ACK, NAK = 0x4F, 0x45
CONFIG_HEADER, STATUS_HEADER = 0x5F, 0x5E
CONFIG_BYTES, STATUS_BYTES = 18, 13
_PACKET_SIZES = {CONFIG_HEADER: CONFIG_BYTES, STATUS_HEADER: STATUS_BYTES}
_WHITESPACE = ('\t\n\v\f\r \x85\xa0\u1680\u2000\u2001\u2002\u2003\u2004\u2005'
               '\u2006\u2007\u2008\u2009\u200a\u2028\u2029\u202f\u205f\u3000')
_SERIAL_INSTALL = '请先安装 pyserial：python -m pip install -r requirements.txt'


@dataclass(frozen=True)
class Configuration:
    volume: int = 2
    speed: int = 6
    pitch: int = 9
    voice_id: int = DEFAULT_VOICE_ID


def encode_text(text):
    if len(text) > 8192 or len(text.encode('utf-16-le', errors='surrogatepass')) > 16384:
        raise ValueError('文本超出 500 字节（GBK）上限。')
    if not text.strip(_WHITESPACE):
        raise ValueError('请输入要播报的文本内容。')
    try:
        payload = text.encode('gbk')
    except UnicodeEncodeError as exc:
        raise ValueError('包含模块不支持的字符，请移除表情或生僻符号。') from exc
    if len(payload) > MAX_TEXT_BYTES:
        raise ValueError('文本超出 500 字节（GBK）上限。')
    return payload


def text_frame(payload):
    payload = memoryview(payload)
    if not 1 <= payload.nbytes <= MAX_TEXT_BYTES:
        raise ValueError('帧载荷必须为 1 到 500 字节。')
    return b'\xfd' + (payload.nbytes + 2).to_bytes(2, 'big') + b'\x01\x01' + bytes(payload)


def status_query_frame():
    return b'\xfd\x00\x01\x21'


def read_config_frame():
    return b'\xfd\x00\x01\x05'


def nearest_level(value, values):
    return min(range(len(values)), key=lambda index: abs(value - values[index]))


def speech_timeout_ms(byte_count, speed):
    count = min(MAX_TEXT_BYTES, max(0, byte_count))
    rate = min(30, max(1, speed))
    return 3000 + (count * 6000 + rate - 1) // rate


def _tag(key, value):
    return f'[{key}{value}]'.encode('ascii')


def volume_command(level):
    return _tag('v', VOLUME_VALUES[min(4, max(0, level))])


def speed_command(level):
    return _tag('s', SPEED_VALUES[min(4, max(0, level))])


def pitch_command(level):
    return pitch_value_command(PITCH_VALUES[level]) if 0 <= level < len(PITCH_VALUES) else b''


def voice_command(index):
    return voice_id_command(VOICE_IDS[index]) if 0 <= index < len(VOICE_IDS) else b''


def pitch_value_command(pitch):
    return _tag('t', pitch) if type(pitch) is int and 1 <= pitch <= 10 else b''


def voice_id_command(voice_id):
    return _tag('m', voice_id) if type(voice_id) is int and 0 <= voice_id <= 255 else b''


def sound_command(pitch, voice_id):
    pitch_tag = pitch_value_command(pitch)
    voice_tag = voice_id_command(voice_id)
    return pitch_tag + voice_tag if pitch_tag and voice_tag else b''


def parse_configuration(reply):
    if len(reply) != CONFIG_BYTES or reply[0] != CONFIG_HEADER:
        return None
    speed, volume, pitch, voice_id = reply[3:7]
    if 1 <= speed <= 30 and 0 <= volume <= 10 and 1 <= pitch <= 10:
        return Configuration(volume, speed, pitch, voice_id)
    return None


class Reply(Enum):
    PENDING = auto()
    ACKNOWLEDGED = auto()
    REJECTED = auto()
    CONFIGURATION = auto()
    INVALID_CONFIGURATION = auto()


class ResponseParser:
    """Feed chunks for one request in receive order."""

    def __init__(self, *, expect_config=False):
        self._expect_config = expect_config
        self._packet = bytearray()
        self.reply = Reply.PENDING
        self.configuration = None

    def feed(self, chunk):
        for code in chunk:
            if self.reply is not Reply.PENDING:
                break
            if self._packet or code in _PACKET_SIZES:
                self._packet.append(code)
                header = self._packet[0]
                if len(self._packet) == _PACKET_SIZES[header]:
                    if header == CONFIG_HEADER and self._expect_config:
                        self.configuration = parse_configuration(self._packet)
                        self.reply = (Reply.CONFIGURATION if self.configuration is not None
                                      else Reply.INVALID_CONFIGURATION)
                    self._packet.clear()
            elif code == NAK:
                self.reply = Reply.REJECTED
            elif code == ACK and not self._expect_config:
                self.reply = Reply.ACKNOWLEDGED
        return self.reply


class TtsResponseError(RuntimeError):
    """The module rejected the request or returned an invalid configuration."""


def list_ports():
    """Return sorted pyserial ListPortInfo entries."""
    try:
        from serial.tools.list_ports import comports
    except ImportError as exc:
        raise RuntimeError(_SERIAL_INSTALL) from exc
    return sorted(comports())


class YdiTtsClient:
    """Run one serial transaction at a time. An injected factory receives pyserial options."""

    list_ports = staticmethod(list_ports)

    def __init__(self, port, *, serial_factory=None):
        if serial_factory is None:
            try:
                from serial import Serial
            except ImportError as exc:
                raise RuntimeError(_SERIAL_INSTALL) from exc
            serial_factory = Serial
        self._port = serial_factory(port=port, baudrate=BAUD_RATE, bytesize=8, parity='N', stopbits=1,
                                    xonxoff=False, rtscts=False, dsrdtr=False)
        self._last_activity = None
        self._speed = Configuration().speed

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_value, traceback):
        self.close()

    def close(self):
        self._port.close()

    def _exchange(self, frame, timeout_ms=NORMAL_TIMEOUT_MS, *, expect_config=False):
        if self._last_activity is not None:
            remaining_gap = self._last_activity + FRAME_GAP_MS / 1000 - time.monotonic()
            if remaining_gap > 0:
                time.sleep(remaining_gap)

        parser = ResponseParser(expect_config=expect_config)
        self._port.reset_input_buffer()
        self._port.write_timeout = timeout_ms / 1000
        self._last_activity = time.monotonic()
        deadline = self._last_activity + timeout_ms / 1000
        if self._port.write(frame) != len(frame):
            raise OSError('串口写入不完整。')

        while parser.reply is Reply.PENDING:
            size = max(1, min(self._port.in_waiting, 256))
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f'等待模块回应超时（{timeout_ms} ms）。')
            self._port.timeout = remaining
            chunk = self._port.read(size)
            if time.monotonic() >= deadline:
                raise TimeoutError(f'等待模块回应超时（{timeout_ms} ms）。')
            parser.feed(chunk)

        if parser.reply is Reply.REJECTED:
            raise TtsResponseError('模块拒绝了命令（NAK）。')
        if parser.reply is Reply.INVALID_CONFIGURATION:
            raise TtsResponseError('模块返回的配置参数超出有效范围。')
        self._last_activity = time.monotonic()
        return parser.configuration

    def test_connection(self):
        self._exchange(status_query_frame())

    def set_volume(self, volume):
        if type(volume) is not int or not 0 <= volume <= 10:
            raise ValueError('音量必须为 0 到 10 的整数。')
        level = nearest_level(volume, VOLUME_VALUES)
        self._exchange(text_frame(volume_command(level)))
        return VOLUME_VALUES[level]

    def set_speed(self, speed):
        if type(speed) is not int or not 1 <= speed <= 30:
            raise ValueError('语速必须为 1 到 30 的整数。')
        level = nearest_level(speed, SPEED_VALUES)
        self._exchange(text_frame(speed_command(level)))
        self._speed = SPEED_VALUES[level]
        return self._speed

    def set_pitch(self, pitch):
        self._exchange(text_frame(pitch_value_command(pitch)))

    def set_voice(self, voice_id):
        self._exchange(text_frame(voice_id_command(voice_id)))

    def set_sound(self, pitch, voice_id):
        self._exchange(text_frame(sound_command(pitch, voice_id)))

    def read_configuration(self):
        config = self._exchange(read_config_frame(), CONFIG_TIMEOUT_MS, expect_config=True)
        self._speed = config.speed
        return config

    def speak(self, text):
        payload = encode_text(text)
        self._exchange(text_frame(payload), speech_timeout_ms(len(payload), self._speed))
