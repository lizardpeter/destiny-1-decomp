# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/item_manager/talent_node.py run the way the responder runs it: as a served worker
(`python -I talent_node.py serve`, one JSON request line {"args", "cwd"} in, the tool's output then
`\\x01D1-ORACLE-END CODE ERROR` out; ps4/d1-server/crates/d1-responder/src/oracle_proc.rs). The responder reads
only the stdout lines, so a failure has to arrive as the tool's JSON line, not as an error text after END.

The first class is offline (stand-in codec, no inputs needed). The second runs the real tool in a real worker
process with the real codec and is skipped, with the reason printed, unless D1_ORACLE, D1_EBOOT and D1_STAGING
(a folder holding content-cache) are set."""
import importlib.util
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

HERE = Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location("test_talent_node_base2", HERE / "test_talent_node.py")
base = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(base)
END = "\x01D1-ORACLE-END"
TOOL = base.TOOL_DIR / "talent_node.py"


def answer(lines):
    """What oracle_proc's ask() makes of one command's output: (stdout text, code, error)."""
    out = []
    for line in lines:
        if END in line:
            out.append(line[:line.index(END)])
            code, _, err = line[line.index(END) + len(END):].strip().partition(" ")
            return "".join(out), int(code), err
        out.append(line)
    raise AssertionError("no END line")


def parsed(text):
    """What player_store's subclass_rebuild reads: the last stdout line that is JSON."""
    for line in reversed(text.splitlines()):
        try:
            return json.loads(line.strip())
        except ValueError:
            continue
    return None


class ServeFramingTests(unittest.TestCase):
    def serve(self, requests, run=None):
        tn = base.load()
        stdin = io.StringIO("".join(json.dumps(r) + "\n" for r in requests))
        stdout = io.StringIO()
        with mock.patch.object(sys, "stdin", stdin), mock.patch.object(sys, "stdout", stdout), \
                mock.patch.object(tn, "_run", run or (lambda a: (print(json.dumps({"ok": True, "grid": a.grid})), 0)[1])), \
                mock.patch.object(tn.m, "WORK", tempfile.mkdtemp()):
            tn.serve()
        return stdout.getvalue().splitlines(keepends=True)

    def args(self, *extra):
        return ["--element", "e", "--peer", "p", "--node", "-1", "--out-element", "o", "--out-peer", "q", *extra]

    def test_each_request_gets_its_json_line_then_an_end_line(self):
        lines = self.serve([{"args": self.args("--grid", "135"), "cwd": os.getcwd()},
                            {"args": self.args("--grid", "134"), "cwd": os.getcwd()}])
        first, rest = lines[:2], lines[2:]
        out, code, err = answer(first)
        self.assertEqual((parsed(out), code, err), ({"ok": True, "grid": 135}, 0, ""))
        out, code, err = answer(rest)
        self.assertEqual((parsed(out), code), ({"ok": True, "grid": 134}, 0))

    def test_an_exception_in_the_tool_still_answers_with_a_json_line(self):
        def boom(a):
            raise OSError("no space left")
        out, code, _ = answer(self.serve([{"args": self.args(), "cwd": os.getcwd()}], run=boom))
        self.assertEqual(code, 1)
        self.assertFalse(parsed(out)["ok"])
        self.assertIn("no space left", parsed(out)["error"])

    def test_a_sys_exit_message_from_a_tool_it_calls_reaches_the_caller(self):
        def gone(a):
            raise SystemExit("d1-oracle could not extract 0x80a5e227: path not found")
        out, code, _ = answer(self.serve([{"args": self.args(), "cwd": os.getcwd()}], run=gone))
        self.assertEqual(code, 1)
        self.assertIn("could not extract", parsed(out)["error"])

    def test_bad_arguments_and_the_next_request_still_work(self):
        lines = self.serve([{"args": ["--nonsense"], "cwd": os.getcwd()}, {"args": self.args("--grid", "7"), "cwd": os.getcwd()}])
        out, code, _ = answer(lines[:2])
        self.assertNotEqual(code, 0)
        self.assertFalse(parsed(out)["ok"])
        out, code, _ = answer(lines[2:])
        self.assertEqual((parsed(out)["ok"], code), (True, 0))


def real_inputs():
    oracle, eboot, staging = (os.environ.get(k) for k in ("D1_ORACLE", "D1_EBOOT", "D1_STAGING"))
    if not (oracle and eboot and staging):
        return "set D1_ORACLE, D1_EBOOT and D1_STAGING (a copy of a staging folder with content-cache) to run the real-codec test"
    if not (os.path.isfile(oracle) and os.path.isfile(eboot) and os.path.isdir(os.path.join(staging, "content-cache"))):
        return "D1_ORACLE, D1_EBOOT or D1_STAGING/content-cache does not exist here"
    return None


_skip = real_inputs()
if _skip:
    print(f"test_talent_node_served: real-codec test skipped: {_skip}", file=sys.stderr)


@unittest.skipIf(_skip, _skip or "")
class RealServedWorkerTests(unittest.TestCase):
    """A real `python -I talent_node.py serve` worker, the real codec, the real grid tool: the served answer must
    equal the plain-process answer for the same call."""

    def test_served_answer_equals_the_plain_process_answer(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            env = dict(os.environ, D1_ITEM_MANAGER_DATA=str(d / "data"), D1_ITEM_MANAGER_NO_FETCH="1")
            sys.path.insert(0, str(base.TOOL_DIR))
            tn = base.load()
            tn.m.WORK = str(d / "mk")
            os.makedirs(tn.m.WORK, exist_ok=True)
            (d / "z.bin").write_bytes(bytes(184))
            tn.m._oracle(["--tag", tn.m.ITEM_TAG, "--decode-file", str(d / "z.bin"), "--out-obj", str(d / "z.obj")])
            obj = bytearray((d / "z.obj").read_bytes())
            obj[0x24:0x26] = (713).to_bytes(2, "little")  # a subclass in the committed table: the peer rebuild runs
            (d / "el.bin").write_bytes(tn.m.encode(tn.m.ITEM_TAG, bytes(obj), "mk"))
            (d / "peer.bin").write_bytes(bytes(1952))
            args = ["--element", str(d / "el.bin"), "--peer", str(d / "peer.bin"), "--node", "-1", "--grid", "135",
                    "--out-element", str(d / "e2.bin"), "--out-peer", str(d / "p2.bin")]
            plain = subprocess.run([sys.executable, "-I", str(TOOL), *args], env=env, capture_output=True, text=True,
                                   stdin=subprocess.DEVNULL, timeout=300)
            self.assertEqual(plain.returncode, 0, plain.stderr[-400:])
            worker = subprocess.Popen([sys.executable, "-I", str(TOOL), "serve"], env=env, stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
            try:
                worker.stdin.write(json.dumps({"args": args, "cwd": str(d)}) + "\n")
                worker.stdin.flush()
                lines = []
                while True:
                    line = worker.stdout.readline()
                    self.assertTrue(line, "the worker stopped")
                    lines.append(line)
                    if END in line:
                        break
            finally:
                worker.kill()
                worker.wait()
            out, code, err = answer(lines)
            self.assertEqual((code, err), (0, ""))
            self.assertEqual(parsed(out), parsed(plain.stdout))
            self.assertTrue(parsed(out)["subclass"])


if __name__ == "__main__":
    unittest.main()
