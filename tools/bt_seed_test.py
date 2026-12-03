"""Minimal torrent seeder + HTTP tracker for testing MatrixPlayer's BT engine.

Creates a 12 MB pseudo-random file, builds a .torrent, serves a tracker on
127.0.0.1:18080 and a peer on 127.0.0.1:16881.
"""
import hashlib
import os
import re
import socket
import struct
import sys
import threading
import time

TMP = os.environ.get("TEMP", r"C:\Users\Henter\AppData\Local\Temp")
FILE_PATH = os.path.join(TMP, "bt_probe_source.bin")
TORRENT_PATH = os.path.join(TMP, "bt_probe.torrent")
SIZE = 12 * 1024 * 1024
PIECE = 256 * 1024
PEER_PORT = 16881
TRACKER_PORT = 18080
INFO_HASH = None
INFO_BYTES = b""
PIECES = []


def bencode(value):
    if isinstance(value, int):
        return b"i%de" % value
    if isinstance(value, bytes):
        return b"%d:%s" % (len(value), value)
    if isinstance(value, str):
        return bencode(value.encode())
    if isinstance(value, list):
        return b"l" + b"".join(bencode(v) for v in value) + b"e"
    if isinstance(value, dict):
        out = b"d"
        for key in sorted(value.keys()):
            out += bencode(key) + bencode(value[key])
        return out + b"e"
    raise TypeError(type(value))


def build_files():
    global INFO_HASH, PIECES, INFO_BYTES
    if not os.path.exists(FILE_PATH) or os.path.getsize(FILE_PATH) != SIZE:
        chunk = bytearray()
        seed = 12345
        block = bytearray()
        for i in range(SIZE):
            seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
            block.append((seed >> 16) & 0xFF)
        with open(FILE_PATH, "wb") as handle:
            handle.write(bytes(block))
    data = open(FILE_PATH, "rb").read()
    PIECES = [hashlib.sha1(data[i:i + PIECE]).digest() for i in range(0, len(data), PIECE)]
    info = {
        "name": "bt_probe_source.bin",
        "piece length": PIECE,
        "pieces": b"".join(PIECES),
        "length": len(data),
    }
    info_bytes = bencode(info)
    INFO_BYTES = info_bytes
    INFO_HASH = hashlib.sha1(info_bytes).digest()
    torrent = {
        "announce": "http://127.0.0.1:%d/announce" % TRACKER_PORT,
        "info": info,
    }
    with open(TORRENT_PATH, "wb") as handle:
        handle.write(bencode(torrent))
    print("torrent written:", TORRENT_PATH, "infohash", INFO_HASH.hex())


def tracker_server():
    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("127.0.0.1", TRACKER_PORT))
    server.listen(8)
    print("tracker on", TRACKER_PORT)
    while True:
        conn, _ = server.accept()
        try:
            request = conn.recv(8192)
            peers = struct.pack("!4sH", socket.inet_aton("127.0.0.1"), PEER_PORT)
            body = bencode({"interval": 60, "peers": peers})
            header = (
                b"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n"
                b"Content-Length: %d\r\nConnection: close\r\n\r\n" % len(body)
            )
            conn.sendall(header + body)
            print("tracker query:", request.split(b" ")[1][:60])
        except Exception as exc:  # noqa: BLE001
            print("tracker error", exc)
        finally:
            conn.close()


def peer_server():
    data = open(FILE_PATH, "rb").read()
    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("127.0.0.1", PEER_PORT))
    server.listen(8)
    print("peer on", PEER_PORT)
    while True:
        conn, _ = server.accept()
        threading.Thread(target=handle_peer, args=(conn, data), daemon=True).start()


def handle_peer(conn, data):
    try:
        handshake = b""
        while len(handshake) < 68:
            chunk = conn.recv(68 - len(handshake))
            if not chunk:
                return
            handshake += chunk
        if handshake[28:48] != INFO_HASH:
            print("peer: info hash mismatch")
            return
        reply = b"\x13BitTorrent protocol" + b"\x00" * 8 + INFO_HASH + b"-PYSEED-000000000000"
        conn.sendall(reply)
        bitfield = bytearray((len(PIECES) + 7) // 8)
        for i in range(len(PIECES)):
            bitfield[i // 8] |= 1 << (7 - (i % 8))
        conn.sendall(struct.pack("!IB", 1 + len(bitfield), 5) + bytes(bitfield))
        print("peer: handshake ok, served", len(PIECES), "pieces")

        buffer = b""
        while True:
            chunk = conn.recv(65536)
            if not chunk:
                return
            buffer += chunk
            while len(buffer) >= 4:
                length = struct.unpack("!I", buffer[:4])[0]
                if len(buffer) < 4 + length:
                    break
                message = buffer[4:4 + length]
                buffer = buffer[4 + length:]
                if not message:
                    continue
                mid = message[0]
                if mid == 2:  # interested
                    conn.sendall(struct.pack("!IB", 1, 1))
                elif mid == 6:  # request
                    index, begin, block_len = struct.unpack("!III", message[1:13])
                    offset = index * PIECE + begin
                    block = data[offset:offset + block_len]
                    conn.sendall(struct.pack("!IBII", 9 + len(block), 7, index, begin) + block)
                elif mid == 20:  # extended
                    ext_id = message[1]
                    body = message[2:]
                    if ext_id == 0:
                        # 回应扩展握手：告诉对端元数据消息请发 id=2。
                        payload = bencode({"m": {"ut_metadata": 2}})
                        conn.sendall(struct.pack("!IBB", 2 + len(payload), 20, 0) + payload)
                    elif ext_id == 2:
                        match = re.search(rb"5:piecei(\d+)e", body)
                        if match:
                            piece = int(match.group(1))
                            chunk = INFO_BYTES[piece * 16384:(piece + 1) * 16384]
                            head = bencode({
                                "msg_type": 1,
                                "piece": piece,
                                "total_size": len(INFO_BYTES),
                            })
                            payload = head + chunk
                            conn.sendall(struct.pack("!IBB", 2 + len(payload), 20, 1) + payload)
    except Exception as exc:  # noqa: BLE001
        print("peer error", exc)
    finally:
        conn.close()


if __name__ == "__main__":
    build_files()
    threading.Thread(target=tracker_server, daemon=True).start()
    threading.Thread(target=peer_server, daemon=True).start()
    if "--once" in sys.argv:
        time.sleep(60)
        sys.exit(0)
    while True:
        time.sleep(1)
