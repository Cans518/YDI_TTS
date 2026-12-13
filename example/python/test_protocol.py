import sys
import unittest
from collections import deque
from unittest.mock import patch

import ydi_tts as tts


STATUS = bytes([0x5E, 0x4F, 0x45, 0x5F]) + bytes(9)
CONFIG = bytes([0x5F, 0x45, 0x4F, 7, 0, 1, 255]) + bytes(11)
ACK = b'\x4f'
NAK = b'\x45'


class ProtocolTests(unittest.TestCase):
    def test_frames_and_boundaries(self):
        self.assertEqual(tts.status_query_frame(), bytes.fromhex('FD 00 01 21'))
        self.assertEqual(tts.read_config_frame(), bytes.fromhex('FD 00 01 05'))
        self.assertEqual(tts.text_frame(b'A'), bytes.fromhex('FD 00 03 01 01 41'))
        payload = bytes(500)
        self.assertEqual(tts.text_frame(payload), bytes.fromhex('FD 01 F6 01 01') + payload)
        with self.assertRaises(TypeError):
            tts.text_frame(1)
        for bad in (b'', bytes(501)):
            with self.subTest(length=len(bad)), self.assertRaises(ValueError):
                tts.text_frame(bad)

    def test_gbk_encoding_and_validation(self):
        self.assertEqual(tts.encode_text('你好'), bytes.fromhex('C4 E3 BA C3'))
        self.assertEqual(tts.encode_text(' 你好 '), bytes.fromhex('20 C4 E3 BA C3 20'))
        self.assertEqual(len(tts.encode_text('你' * 250)), 500)
        for text, message in (('', '请输入'), ('\t\u3000\u2009', '请输入'), ('🚀', '不支持'),
                              ('\ud800', '不支持'), ('你' * 251, '500'), ('a' * 8193, '500')):
            with self.subTest(length=len(text), message=message), self.assertRaisesRegex(ValueError, message):
                tts.encode_text(text)

    def test_tags_and_level_bounds(self):
        tags = (
            (tts.volume_command, (b'[v2]', b'[v4]', b'[v6]', b'[v8]', b'[v10]')),
            (tts.speed_command, (b'[s6]', b'[s12]', b'[s18]', b'[s24]', b'[s30]')),
            (tts.pitch_command, (b'[t2]', b'[t4]', b'[t6]', b'[t8]', b'[t10]')),
            (tts.voice_command, (b'[m3]', b'[m51]', b'[m52]', b'[m53]', b'[m54]', b'[m55]', b'[m56]', b'[m57]')),
        )
        for command, expected in tags:
            with self.subTest(command=command.__name__):
                self.assertEqual(tuple(map(command, range(len(expected)))), expected)
        self.assertEqual(tts.volume_command(-1), b'[v2]')
        self.assertEqual(tts.speed_command(5), b'[s30]')
        self.assertEqual(tts.pitch_command(-1), b'')
        self.assertEqual(tts.pitch_command(5), b'')
        self.assertEqual(tts.voice_command(-1), b'')
        self.assertEqual(tts.voice_command(8), b'')
        self.assertEqual(tts.pitch_value_command(1), b'[t1]')
        self.assertEqual(tts.pitch_value_command(11), b'')
        self.assertEqual(tts.voice_id_command(0), b'[m0]')
        self.assertEqual(tts.voice_id_command(256), b'')
        self.assertEqual(tts.sound_command(9, tts.DEFAULT_VOICE_ID), b'[t9][m56]')
        self.assertEqual(tts.sound_command(0, 56), b'')
        self.assertEqual(tts.text_frame(tts.sound_command(10, 255)), b'\xfd\x00\x0d\x01\x01[t10][m255]')
        self.assertEqual(tts.nearest_level(3, tts.VOLUME_VALUES), 0)

    def test_configuration_shape_and_ranges(self):
        self.assertEqual(tts.parse_configuration(CONFIG), tts.Configuration(0, 7, 1, 255))
        self.assertIsNone(tts.parse_configuration(CONFIG[:-1]))
        self.assertIsNone(tts.parse_configuration(CONFIG + b'\x00'))
        for index, bad in ((0, 0x5E), (3, 0), (3, 31), (4, 11), (5, 0), (5, 11)):
            with self.subTest(index=index, bad=bad):
                packet = bytearray(CONFIG)
                packet[index] = bad
                self.assertIsNone(tts.parse_configuration(packet))
        top = bytes([0x5F, 0, 0, 30, 10, 10, 0]) + bytes(11)
        self.assertEqual(tts.parse_configuration(top), tts.Configuration(10, 30, 10, 0))

    def test_stream_all_split_points_and_byte_by_byte(self):
        stream = b'\x00' + STATUS + CONFIG + ACK
        for expect_config, terminal in ((False, tts.Reply.ACKNOWLEDGED), (True, tts.Reply.CONFIGURATION)):
            end = len(stream) - int(expect_config)
            for split in range(end):
                with self.subTest(expect_config=expect_config, split=split):
                    parser = tts.ResponseParser(expect_config=expect_config)
                    self.assertIs(parser.feed(stream[:split]), tts.Reply.PENDING)
                    self.assertIs(parser.feed(stream[split:]), terminal)
            parser = tts.ResponseParser(expect_config=expect_config)
            for byte in stream[:end - 1]:
                self.assertIs(parser.feed(bytes([byte])), tts.Reply.PENDING)
            self.assertIs(parser.feed(stream[end - 1:end]), terminal)

    def test_reply_precedence_and_invalid_configuration(self):
        parser = tts.ResponseParser(expect_config=True)
        self.assertIs(parser.feed(ACK + STATUS), tts.Reply.PENDING)
        self.assertIs(parser.feed(NAK + CONFIG), tts.Reply.REJECTED)
        self.assertIs(parser.feed(CONFIG), tts.Reply.REJECTED)
        invalid = CONFIG[:3] + b'\x00' + CONFIG[4:]
        self.assertIs(tts.ResponseParser().feed(invalid + ACK), tts.Reply.ACKNOWLEDGED)
        parser = tts.ResponseParser(expect_config=True)
        self.assertIs(parser.feed(invalid + CONFIG), tts.Reply.INVALID_CONFIGURATION)

    def test_speech_timeout_ceiling_and_clamps(self):
        self.assertEqual(tts.speech_timeout_ms(4, 6), 7000)
        self.assertEqual(tts.speech_timeout_ms(4, 7), 6429)
        self.assertEqual(tts.speech_timeout_ms(-1, 30), 3000)
        self.assertEqual(tts.speech_timeout_ms(501, 0), 3003000)
        self.assertEqual(tts.speech_timeout_ms(500, 31), 103000)


class FakeClock:
    def __init__(self):
        self.now = 0.0

    def monotonic(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class FakeSerial:
    def __init__(self, clock, replies):
        self.clock = clock
        self.replies = deque(replies)
        self.chunks = deque([NAK])  # Stale data from before the first write.
        self.writes = []
        self.read_timeouts = []
        self.closed = False
        self.short_write = False
        self.write_delay = 0.0

    def open(self, **kwargs):
        self.options = kwargs
        return self

    def reset_input_buffer(self):
        self.chunks.clear()

    def write(self, frame):
        self.writes.append((self.clock.now, self.write_timeout, frame))
        self.clock.sleep(self.write_delay)
        if self.short_write:
            return len(frame) - 1
        self.chunks.extend(self.replies.popleft())
        return len(frame)

    @property
    def in_waiting(self):
        return len(self.chunks[0]) if self.chunks else 0

    def read(self, size):
        self.read_timeouts.append(self.timeout)
        if not self.chunks:
            self.clock.sleep(self.timeout)
            return b''
        chunk = self.chunks.popleft()
        assert size == len(chunk)
        self.clock.sleep(0.002)
        return chunk

    def close(self):
        self.closed = True


class ClientTests(unittest.TestCase):
    def setUp(self):
        self.clock = FakeClock()
        time_patch = patch.object(tts, 'time', self.clock)
        time_patch.start()
        self.addCleanup(time_patch.stop)

    def test_full_serial_flow_and_frame_gap(self):
        fake = FakeSerial(self.clock, [
            [STATUS[:3], STATUS[3:] + ACK], [ACK], [ACK], [ACK], [ACK], [ACK],
            [ACK + STATUS[:5], STATUS[5:] + CONFIG[:3], CONFIG[3:]], [ACK],
        ])
        with tts.YdiTtsClient('fake', serial_factory=fake.open) as client:
            self.assertEqual(fake.options, dict(port='fake', baudrate=115200, bytesize=8, parity='N',
                                                stopbits=1, xonxoff=False, rtscts=False, dsrdtr=False))
            client.test_connection()
            self.assertEqual(client.set_volume(3), 2)
            self.assertEqual(client.set_speed(14), 12)
            client.set_pitch(1)
            client.set_voice(255)
            client.set_sound(10, 56)
            self.assertEqual(client.read_configuration(), tts.Configuration(0, 7, 1, 255))
            client.speak('你好')
        self.assertTrue(fake.closed)
        frames = [frame for _, _, frame in fake.writes]
        self.assertEqual(frames, [
            bytes.fromhex('FD 00 01 21'), b'\xfd\x00\x06\x01\x01[v2]', b'\xfd\x00\x07\x01\x01[s12]',
            b'\xfd\x00\x06\x01\x01[t1]', b'\xfd\x00\x08\x01\x01[m255]',
            b'\xfd\x00\x0c\x01\x01[t10][m56]', bytes.fromhex('FD 00 01 05'),
            bytes.fromhex('FD 00 06 01 01 C4 E3 BA C3'),
        ])
        self.assertEqual([timeout for _, timeout, _ in fake.writes], [1.0] * 6 + [2.0, 6.429])
        for index, read_count in enumerate((2, 1, 1, 1, 1, 1, 3)):
            self.assertAlmostEqual(fake.writes[index + 1][0] - fake.writes[index][0], 0.035 + 0.002 * read_count)

    def test_timeout_counts_write_and_partial_read_and_closes(self):
        fake = FakeSerial(self.clock, [[STATUS[:3]]])
        fake.write_delay = 0.25
        with self.assertRaisesRegex(TimeoutError, '1000 ms'):
            with tts.YdiTtsClient('fake', serial_factory=fake.open) as client:
                client.test_connection()
        self.assertTrue(fake.closed)
        self.assertAlmostEqual(self.clock.now, 1.0)
        self.assertAlmostEqual(fake.read_timeouts[0], 0.75)
        self.assertAlmostEqual(fake.read_timeouts[1], 0.748)

    def test_errors_and_speed_changes_only_after_ack(self):
        invalid = CONFIG[:4] + b'\x0b' + CONFIG[5:]
        fake = FakeSerial(self.clock, [[ACK], [NAK], [invalid], [ACK]])
        with tts.YdiTtsClient('fake', serial_factory=fake.open) as client:
            for command, params in ((client.set_speed, (0,)), (client.set_volume, (11,)),
                                    (client.set_pitch, (0,)), (client.set_voice, (256,)),
                                    (client.set_sound, (11, 56)), (client.speak, ('🚀',))):
                with self.subTest(command=command.__name__), self.assertRaises(ValueError):
                    command(*params)
            self.assertEqual(fake.writes, [])
            client.set_speed(24)
            with self.assertRaisesRegex(tts.TtsResponseError, 'NAK'):
                client.set_speed(12)
            with self.assertRaisesRegex(tts.TtsResponseError, '有效范围'):
                client.read_configuration()
            client.speak('你好')
            self.assertEqual(fake.writes[-1][1], 4.0)
            fake.short_write = True
            with self.assertRaisesRegex(OSError, '写入不完整'):
                client.test_connection()

    def test_pyserial_is_only_needed_for_real_ports(self):
        message = '请先安装 pyserial：python -m pip install pyserial'
        with patch.dict(sys.modules, {'serial': None}):
            with self.assertRaises(RuntimeError) as client_error:
                tts.YdiTtsClient('fake')
            with self.assertRaises(RuntimeError) as list_error:
                tts.list_ports()
        self.assertEqual(str(client_error.exception), message)
        self.assertEqual(str(list_error.exception), message)


if __name__ == '__main__':
    unittest.main()
