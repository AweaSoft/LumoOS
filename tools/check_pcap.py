import struct
import sys


def read_exact(source, count):
    data = source.read(count)
    if len(data) != count:
        raise ValueError('truncated PCAP')
    return data


def inspect(path):
    requests = 0
    replies = 0
    frames = 0
    with open(path, 'rb') as source:
        header = read_exact(source, 24)
        magic = header[:4]
        if magic in (b'\xd4\xc3\xb2\xa1', b'\x4d\x3c\xb2\xa1'):
            endian = '<'
        elif magic in (b'\xa1\xb2\xc3\xd4', b'\xa1\xb2\x3c\x4d'):
            endian = '>'
        else:
            raise ValueError('not a classic PCAP file')
        if struct.unpack_from(endian + 'I', header, 20)[0] != 1:
            raise ValueError('PCAP link type is not Ethernet')
        while True:
            record = source.read(16)
            if not record:
                break
            if len(record) != 16:
                raise ValueError('truncated PCAP record')
            _, _, size, original = struct.unpack(endian + 'IIII', record)
            if size > 16 * 1024 * 1024 or size > original:
                raise ValueError('invalid PCAP packet size')
            packet = read_exact(source, size)
            frames += 1
            if len(packet) < 42 or packet[12:18] != b'\x08\x06\x00\x01\x08\x00' or packet[18:20] != b'\x06\x04':
                continue
            if packet[:6] == b'\xff' * 6 and packet[20:22] == b'\x00\x01' and packet[28:32] == bytes((10, 0, 2, 15)) and packet[38:42] == bytes((10, 0, 2, 2)):
                requests += 1
            if packet[20:22] == b'\x00\x02' and packet[28:32] == bytes((10, 0, 2, 2)) and packet[38:42] == bytes((10, 0, 2, 15)):
                replies += 1
    print('Ethernet frames:', frames)
    print('ARP requests 10.0.2.15 -> 10.0.2.2:', requests)
    print('ARP replies 10.0.2.2 -> 10.0.2.15:', replies)
    return 0 if requests else 1


def main():
    if len(sys.argv) > 2:
        raise SystemExit('Usage: python3 tools/check_pcap.py [dump.pcap]')
    try:
        result = inspect(sys.argv[1] if len(sys.argv) == 2 else 'dump.pcap')
    except (OSError, ValueError, struct.error) as error:
        print('Error:', error, file=sys.stderr)
        return 2
    return result


if __name__ == '__main__':
    raise SystemExit(main())
