"""A pretend device and a pretend agent talk to the real app. Needs Python 3.13 or later.

Run: python3 tests/test_app.py   (after ./build.sh)"""
import json, os, pty, select, socket, ssl, subprocess, tempfile, threading, time, tty, unittest
from pathlib import Path

APP = str(Path(__file__).resolve().parents[1] / "build/Touchstone.app/Contents/MacOS/Touchstone")
KEY = "ab" * 32


def wait(check, seconds=5):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        value = check()
        if value:
            return value
        time.sleep(.03)
    raise AssertionError("timed out")


class Case(unittest.TestCase):
    mode = None

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name) / "data"
        self.folder.mkdir()
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            self.port = probe.getsockname()[1]
        self.env = dict(os.environ, TOUCHSTONE_FOLDER=str(self.folder), TOUCHSTONE_PORT=str(self.port),
                        TOUCHSTONE_DESIGNS=str(Path(self.temp.name) / "own"))
        self.prepare()
        self.app = subprocess.Popen([APP, self.mode], env=self.env, stderr=subprocess.DEVNULL)
        self.addCleanup(lambda: (self.app.kill(), self.app.wait()))

    def prepare(self):
        pass

    def notes(self, *rows):
        tmp = self.folder / "tmp"
        tmp.write_text(json.dumps(list(rows)))
        tmp.replace(self.folder / "inbox.json")


class Device:
    def __init__(self, port, key=KEY, identity="slate"):
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        context.check_hostname = False
        context.verify_mode = ssl.CERT_NONE
        context.maximum_version = ssl.TLSVersion.TLSv1_2
        context.set_ciphers("PSK")
        context.set_psk_client_callback(lambda hint: (identity, bytes.fromhex(key)))
        self.link = context.wrap_socket(socket.create_connection(("127.0.0.1", port), 5))
        self.link.settimeout(5)
        self.data = b""

    def read(self, size=None):
        while (len(self.data) < size) if size else (b"\n" not in self.data):
            more = self.link.recv(4096)
            if not more:
                raise ConnectionError("closed")
            self.data += more
        cut = size or self.data.index(b"\n") + 1
        out, self.data = self.data[:cut], self.data[cut:]
        return out

    def update(self, answer=b"ACK"):
        line = self.read()
        if line.startswith(b"UI1 "):
            _, seq, size = line.split()
            message = self.read(int(size))
        else:
            message = json.loads(line)
            seq = b"%d" % message["seq"]
        if answer:
            self.link.sendall(answer + b" " + seq + b"\n")
        return message

    def close(self):
        self.link.close()


class LinkTests(Case):
    mode = "--test-link"

    def prepare(self):
        (self.folder / "pair.key").write_text(KEY)
        self.notes({"text": "Café · next", "done": False, "at": 5, "extra": 1}, {"text": "Old", "done": True})

    def connect(self, **options):
        def attempt():
            try:
                return Device(self.port, **options)
            except ConnectionRefusedError:
                return None
        device = wait(attempt)
        self.addCleanup(device.close)
        return device

    def test_notes_arrive_and_follow_changes(self):
        device = self.connect()
        first = device.update()
        self.assertEqual({"v", "seq", "time", "date", "rows", "taps"}, set(first))
        self.assertIs(True, first["taps"])
        self.assertRegex(first["time"], r"^[0-2]\d:[0-5]\d$")
        self.assertLessEqual(len(first["date"]), 17)
        self.assertEqual([("Cafe - next", False), ("Old", True)], [(r["text"], r["done"]) for r in first["rows"]])
        self.assertTrue(all(set(r) == {"id", "text", "done"} and len(r["id"]) == 16 for r in first["rows"]))
        self.notes({"text": "New", "done": False}, {"text": "Café · next", "done": False}, {"text": "Old", "done": True})
        started = time.monotonic()
        second = device.update()
        self.assertLess(time.monotonic() - started, 1)
        self.assertEqual("New", second["rows"][0]["text"])
        self.assertEqual([r["id"] for r in first["rows"]], [r["id"] for r in second["rows"]][1:])
        (self.folder / "inbox.json").write_text("{broken")
        self.assertFalse(select.select([device.link], [], [], .6)[0])
        self.notes(*({"text": "/" * 160, "done": False} for _ in range(30)))
        self.assertEqual(12, len(device.update()["rows"]))

    def test_taps_are_confirmed_and_acted_on_once(self):
        device = self.connect()
        device.update()
        for line in (b"TAP 7 send:approve\n", b"TAP 8 set:note-3\n", b"TAP 7 send:approve\n", b"TAP 9 go:note-1\n"):
            device.link.sendall(line)
            self.assertEqual(b"GOT " + line.split()[1] + b"\n", device.read())
        wait(lambda: (self.folder / "taps.txt").exists() and len((self.folder / "taps.txt").read_text().split()) == 3)
        self.assertEqual(["send:approve", "set:note-3", "go:note-1"], (self.folder / "taps.txt").read_text().split())
        self.notes({"text": "Still in step", "done": False})
        self.assertEqual("Still in step", device.update()["rows"][0]["text"])
        device.link.sendall(b"TAP 10 shell:rm\n")
        with self.assertRaises((ssl.SSLError, ConnectionError, OSError)):
            device.read()

    def test_wrong_key_or_name_is_refused(self):
        self.connect().update()
        for options in ({"key": "cd" * 32}, {"identity": "other"}):
            with self.assertRaises((ssl.SSLError, ConnectionError, OSError)):
                Device(self.port, **options).read()

    def test_designs_are_sent_confirmed_refused_and_restored(self):
        device = self.connect()
        device.update()
        good, bad = b"a" * 16 + b"\1design", b"b" * 16 + b"\1broken"
        (self.folder / "layout.request").write_bytes(good)
        self.assertEqual(good, device.update())
        wait(lambda: (self.folder / "layout.applied").exists())
        (self.folder / "layout.request").write_bytes(bad)
        self.assertEqual(bad, device.update(b"NACK"))
        self.assertEqual(good, device.update())
        self.assertEqual(b"b" * 16, (self.folder / "layout.rejected").read_bytes())
        self.assertEqual(good, (self.folder / "layout.applied").read_bytes())
        device.close()
        again = self.connect()  # power came back: notes first, then the last good design
        self.assertIn("rows", again.update())
        self.assertEqual(good, again.update())

    def test_returning_device_replaces_a_dead_connection(self):
        old = self.connect()
        old.update()
        new = self.connect()
        self.assertIn("rows", new.update())
        with self.assertRaises((ssl.SSLError, ConnectionError, OSError)):
            old.read()

    def test_silence_and_wrong_answers_end_the_connection(self):
        device = self.connect()
        device.update(b"HELLO")
        with self.assertRaises((ssl.SSLError, ConnectionError, OSError)):
            device.read()
        device = self.connect()
        device.link.settimeout(9)
        device.update(None)
        with self.assertRaises((ssl.SSLError, ConnectionError, OSError)):
            device.read()


class AgentTests(Case):
    mode = "--test-agent"

    def ask(self, *calls):
        lines = [dict(jsonrpc="2.0", id=0, method="initialize", params={})]
        lines += [dict(jsonrpc="2.0", id=i + 1, method="tools/call", params=dict(name=n, arguments=a)) for i, (n, a) in enumerate(calls)]
        run = subprocess.run([APP, "--mcp"], input="".join(json.dumps(x) + "\n" for x in lines), env=self.env, capture_output=True, text=True, timeout=30)
        return [json.loads(x)["result"] for x in run.stdout.splitlines()][1:]

    def test_an_agent_can_post_and_preview_but_not_read_or_publish(self):
        wait(lambda: (self.folder / "agent/session").exists())
        status = lambda state, text: ("post_status", dict(agent="Claude Code", state=state, detail=text))
        replies = self.ask(("add_note", dict(text="Buy stamps")), status("working", "Starting"), status("waiting", "Can this go live?"),
                           ("get_screen", {}), status("dancing", "x"), ("add_note", dict(text="x" * 161)),
                           ("preview_screen", dict(landscape=[["page", "home", "#112233"], ["text", 24, 30, 320, "Hello", 24, "#ffffff"]])),
                           ("preview_screen", dict(landscape=[["page", "home", "#112233"], ["text", 24, 30, 320, "{capture0}", 24, "#ffffff"]])),
                           ("preview_screen", dict(landscape=[["shell", "rm"]])), ("publish_screen", dict(preview_id="0" * 32)))
        self.assertEqual([False, False, False, False, True, True, False, True, True, True], [r["isError"] for r in replies])
        self.assertNotIn("stamps", json.dumps(replies))
        guide = self.ask(("get_guide", {}))[0]["content"][0]["text"]
        self.assertIn("800 × 480", guide)
        self.assertIn("## Drawing", guide)
        rows = json.loads((self.folder / "inbox.json").read_text())
        self.assertEqual(["Claude Code · waiting · Can this go live?", "Buy stamps"], [r["text"] for r in rows])
        self.assertFalse((self.folder / "layout.request").exists())

    def test_an_agent_can_wait_for_a_button(self):
        wait(lambda: (self.folder / "agent/session").exists())
        none, pressed = self.ask(("get_taps", {}), ("get_taps", dict(after=0, wait_seconds=20)))
        self.assertEqual({"latest": 0, "taps": []}, json.loads(none["content"][0]["text"]))
        reply = json.loads(pressed["content"][0]["text"])
        self.assertEqual((1, "approve"), (reply["latest"], reply["taps"][0]["button"]))

    def test_the_app_must_be_open(self):
        wait(lambda: (self.folder / "agent/session").exists())
        self.app.kill(); self.app.wait()
        self.assertIn("Open the Touchstone app", self.ask(("get_screen", {}))[0]["content"][0]["text"])


class CableTests(unittest.TestCase):
    """The app's side of connecting a device by cable, against a scripted device."""

    name = "SLATE NAME Zo\u00eb\u2019s Touchstone\r\n".encode()

    def connect(self, after_pair, network="Home \u2019s Wi-Fi", password='p"a/ss\\word1', noise=b"", mode=()):
        ours, theirs = pty.openpty()
        tty.setraw(theirs)
        self.sent = None
        finished = threading.Event()

        def device():
            data = b""
            while not finished.is_set():
                # Closing a terminal that another thread is reading would hang on macOS.
                if not select.select([ours], [], [], .1)[0]:
                    continue
                data += os.read(ours, 4096)
                while b"\n" in data:
                    line, data = data.split(b"\n", 1)
                    if line == b"ID?":
                        os.write(ours, noise + b"SLATE ID aabbccddeeff\r\n")
                    elif line == b"NAME?":
                        os.write(ours, self.name)
                    elif line:
                        self.sent = line
                        for reply in after_pair:
                            os.write(ours, reply + b"\r\n")
        worker = threading.Thread(target=device, daemon=True)
        worker.start()
        with tempfile.TemporaryDirectory() as folder:
            env = dict(os.environ, TOUCHSTONE_FOLDER=folder, TOUCHSTONE_CABLE=os.ttyname(theirs))
            run = subprocess.run([APP, "--test-connect", *mode], input=f"{network}\n{password}\n", env=env, capture_output=True, text=True, timeout=90)
            key = Path(folder) / "pair.key"
            self.key = key.read_text() if key.exists() else None
            name = Path(folder) / "name.txt"
            self.learned = name.read_text() if name.exists() else None
        finished.set(); worker.join()
        os.close(ours); os.close(theirs)
        return run.stdout.strip().splitlines()

    def test_details_reach_the_device_exactly(self):
        lines = self.connect([b"SLATE PAIR OK", b"SLATE WIFI CONNECTING", b"SLATE WIFI UP", b"SLATE LINK UP", b"SLATE ACK 1"],
                             noise=b"boot noise \xff\xfe\r\n")
        self.assertEqual("Connected", lines[-1])
        sent = json.loads(self.sent)
        self.assertEqual({"cmd", "ssid", "password", "host", "key"}, set(sent))
        self.assertEqual(("pair", "Home \u2019s Wi-Fi", 'p"a/ss\\word1', self.key), (sent["cmd"], sent["ssid"], sent["password"], sent["key"]))
        self.assertRegex(sent["host"], r"^\d+\.\d+\.\d+\.\d+$")
        self.assertLessEqual(len(self.sent), 511)
        self.assertNotIn("word1", "\n".join(lines))
        self.assertEqual("Zoe's Touchstone", self.learned)

    def test_an_older_device_without_a_name_still_connects(self):
        self.name = b"SLATE PAIR ERROR\r\n"
        self.assertEqual("Connected", self.connect([b"SLATE PAIR OK", b"SLATE WIFI UP", b"SLATE LINK UP", b"SLATE ACK 1"])[-1])
        self.assertIsNone(self.learned)

    def test_networks_are_listed_and_added(self):
        replies = ["SLATE NETWORK - Far away".encode(), "SLATE NETWORK * Caf\u00e9 Home".encode(), b"SLATE NETWORKS 2"]
        self.assertEqual(["Caf\u00e9 Home", "Far away", "Done"], self.connect(replies, mode=["list"]))
        self.assertEqual("1 in range", self.connect(replies, mode=["suggest"])[-2])
        self.assertEqual("0 in range", self.connect(replies[:1] + replies[2:], mode=["suggest"])[-2])
        self.assertEqual(["Done"], self.connect([b"SLATE NETWORK OK"], mode=["add"]))
        self.assertEqual({"cmd": "wifi", "ssid": "Home \u2019s Wi-Fi", "password": 'p"a/ss\\word1'}, json.loads(self.sent))
        self.assertIn("room for five", self.connect([b"SLATE NETWORK ERROR"], mode=["add"])[-1])
        self.assertIn("8 to 63", self.connect([], password="short", mode=["add"])[-1])
        self.assertIsNone(self.key)

    def test_refusal_is_explained(self):
        self.assertIn("accept those details", self.connect([b"SLATE PAIR ERROR"])[-1])


if __name__ == "__main__":
    unittest.main(verbosity=1)
