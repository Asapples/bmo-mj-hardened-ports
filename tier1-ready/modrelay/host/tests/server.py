import socket
import struct
import subprocess
import sys
import time
from contextlib import ExitStack

MAGIC = 0x4D524C31


def pack(kind, game=19, protocol=1, room=2, peer=0, channel=0, payload=b""):
    return struct.pack("!8I", MAGIC, kind, game, protocol, room, peer, channel, len(payload)) + payload


def read_exact(connection, size):
    result = bytearray()
    while len(result) < size:
        chunk = connection.recv(size - len(result))
        if not chunk:
            raise EOFError
        result.extend(chunk)
    return bytes(result)


def read(connection):
    header = struct.unpack("!8I", read_exact(connection, 32))
    return header, read_exact(connection, header[-1])


def connect(port, **identity):
    connection = socket.create_connection(("127.0.0.1", port), timeout=2)
    connection.sendall(pack(1, **identity))
    return connection


def silent(connection):
    connection.settimeout(.15)
    try:
        unexpected = connection.recv(1)
        raise AssertionError(f"Unexpected network data {unexpected!r}")
    except TimeoutError:
        pass
    finally:
        connection.settimeout(2)


with socket.socket() as reservation:
    reservation.bind(("127.0.0.1", 0))
    port = reservation.getsockname()[1]
with subprocess.Popen([sys.argv[1], "--bind", "127.0.0.1", "--port", str(port)]) as server:
    try:
        deadline = time.monotonic() + 5
        while True:
            try:
                first = connect(port)
                break
            except ConnectionRefusedError:
                if time.monotonic() >= deadline or server.poll() is not None:
                    raise
                time.sleep(.05)
        with ExitStack() as stack:
            stack.enter_context(first)
            welcome, _ = read(first)
            assert welcome[1] == 3
            sender = welcome[5]
            second = stack.enter_context(connect(port))
            assert read(second)[0][1] == 3
            assert read(second)[0][1:6] == (4, 19, 1, 2, sender)
            assert read(first)[0][1] == 4
            isolated = [stack.enter_context(connect(port, **identity)) for identity in
                        ({"game": 20}, {"protocol": 2}, {"room": 3})]
            for connection in isolated:
                assert read(connection)[0][1] == 3

            payload = bytes(range(256)) * 560
            frame = pack(2, channel=77, payload=payload)
            for offset in range(0, len(frame), 1931):
                first.sendall(frame[offset:offset + 1931])
            header, content = read(second)
            assert header[1:7] == (2, 19, 1, 2, sender, 77) and content == payload
            silent(first)
            for connection in isolated:
                silent(connection)

            first.sendall(pack(2, peer=sender + 1, channel=77, payload=b"spoof"))
            assert read(second)[0][1:6] == (5, 19, 1, 2, sender)
            assert not first.recv(1)

            # A client that stops reading must receive the newest pose when it
            # resumes. A full queue of older poses used to disconnect it.
            paused = stack.enter_context(socket.socket())
            paused.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 8192)
            paused.settimeout(8)
            paused.connect(("127.0.0.1", port))
            paused.sendall(pack(1, room=9))
            assert read(paused)[0][1] == 3
            active = stack.enter_context(connect(port, room=9))
            assert read(active)[0][1] == 3
            assert read(active)[0][1] == 4
            assert read(paused)[0][1] == 4
            for sequence in range(24):
                pose = bytes([sequence]) * (256 * 1024)
                # Packed and plain snapshots of one lane supersede each other.
                active.sendall(pack(2, room=9, channel=1 | (sequence % 2) << 31, payload=pose))
            active.sendall(pack(2, room=9, channel=0xfe000002, payload=b"after poses"))
            latest = None
            while True:
                header, data = read(paused)
                if header[6] == 0xfe000002:
                    assert data == b"after poses"
                    break
                assert header[1] == 2 and header[6] & 0x7fffffff == 1
                latest = data[0]
            assert latest == 23
        if len(sys.argv) > 2:
            fixtures = [subprocess.Popen([sys.argv[2], str(port), "1"])]
            try:
                time.sleep(.4)
                fixtures.append(subprocess.Popen([sys.argv[2], str(port), "2"]))
                results = [fixture.wait(timeout=8) for fixture in fixtures]
                assert results == [0, 0], results
            finally:
                for fixture in fixtures:
                    if fixture.poll() is None:
                        fixture.terminate()
                        fixture.wait()
        if len(sys.argv) > 3:
            identity = {"game": 37, "protocol": 2, "room": 7}
            other_game = {"game": 41, "protocol": 5, "room": 7}
            other_room = {"game": 37, "protocol": 2, "room": 8}
            with connect(port, **identity) as probe, connect(port, **other_game) as unrelated, \
                    connect(port, **other_room) as isolated:
                assert read(probe)[0][1] == 3
                target = read(unrelated)[0]
                assert target[1] == 3 and read(isolated)[0][1] == 3
                for client, address, title in ((probe, identity, b"Game A"), (unrelated, other_game, b"Game B"),
                                                (isolated, other_room, b"Other room")):
                    client.sendall(pack(2, channel=0xfe000001, payload=b"Test player", **address))
                    client.sendall(pack(2, channel=0xfe000003, payload=title, **address))
                time.sleep(.05)

                with socket.create_connection(("127.0.0.1", port), timeout=2) as catalogue:
                    catalogue.sendall(pack(6, game=0, protocol=0, room=7))
                    roster = {}
                    while True:
                        header, data = read(catalogue)
                        if header[1] == 8:
                            break
                        assert header[1] == 7
                        roster[header[2]] = data
                    assert roster == {37: b"Test player\0Game A", 41: b"Test player\0Game B"}, roster
                with subprocess.Popen([sys.argv[3], "--peer", str(target[5]), "--port", str(port), "--room", "7",
                                       "--frozen", "--headless"], stdin=subprocess.DEVNULL) as loopback:
                    try:
                        assert read(unrelated)[0][1] == 4
                        pose = bytes(range(200))
                        probe.sendall(pack(2, channel=1, payload=b"wrong game", **identity))
                        unrelated.sendall(pack(2, channel=1, payload=pose, **other_game))
                        replacement_sent = False
                        echoes = 0
                        while echoes < 3:
                            header, data = read(unrelated)
                            if header[6] == 0xfe000001:
                                assert data == b"Loopback"
                            elif header[6] == 0xffffff:
                                assert data == pose and header[2:5] == (41, 5, 7)
                                echoes += 1
                                if not replacement_sent:
                                    unrelated.sendall(pack(2, channel=1, payload=b"replacement", **other_game))
                                    replacement_sent = True
                        silent(probe)
                    finally:
                        loopback.terminate()
    finally:
        server.terminate()
