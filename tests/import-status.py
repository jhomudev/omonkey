"""Public CLI contract against a scripted, isolated daemon socket."""
import json
import os
import socket
import subprocess
import sys
import tempfile
import unittest

BINARY = sys.argv.pop(1)
START = dict(ok=True, error='', busy=True, importing=True, importId='operation-1')
QUERY = ['import-status', 'operation-1']
PATH = '/example/pack'


class ImportStatus(unittest.TestCase):
    def exchange(self, args, replies, result):
        # AF_UNIX addresses have a small fixed limit, even when TMPDIR does not.
        with tempfile.TemporaryDirectory(dir='/tmp') as runtime, socket.socket(socket.AF_UNIX) as server:
            server.bind(f'{runtime}/omonkey-{os.getuid()}.sock')
            server.listen()
            server.settimeout(4)
            with subprocess.Popen([BINARY, *args], env=dict(os.environ, XDG_RUNTIME_DIR=runtime),
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE) as proc:
                try:
                    for request, reply in replies:
                        conn, _ = server.accept()
                        with conn, conn.makefile('rb') as stream:
                            self.assertEqual(json.loads(stream.readline()), request)
                            if reply is None:  # stay connected past the reply deadline
                                proc.wait(timeout=5)
                            elif isinstance(reply, bytes):
                                conn.sendall(reply)
                            else:
                                conn.sendall(json.dumps(reply).encode() + b'\n')
                    out, err = proc.communicate(timeout=5)
                finally:
                    if proc.poll() is None:
                        proc.kill()
                server.setblocking(False)
                with self.assertRaises(BlockingIOError):
                    server.accept()  # no resubmission queued after the last reply
                self.assertEqual(err, b'')
                self.assertEqual(json.loads(out), result)
                self.assertEqual(proc.returncode, 0 if result['ok'] else 1)

    def test_wait_only_for_own_import(self):
        done = dict(START, importing=False, busy=True)  # concurrent download
        self.exchange(['import', PATH], [(['import', PATH], START), (QUERY, done)], done)

    def test_legacy_waits_for_busy_and_returns_final_status(self):
        accepted = dict(ok=True, error='', busy=True, importing=True)
        pending = dict(accepted, importing=False, ok=False, error='Audio unavailable.')
        for done in (dict(accepted, importing=False, busy=False), dict(pending, busy=False)):
            with self.subTest(done=done):
                self.exchange(['import', PATH], [(['import', PATH], accepted),
                              (['status'], pending), (['status'], done)], done)

    def test_rejected_import_is_not_retried(self):
        rejected = dict(ok=False, error='Busy.', busy=True, importing=True)
        self.exchange(['import', PATH], [(['import', PATH], rejected)], rejected)

    def test_conversion_error(self):
        failed = dict(START, importing=False, busy=False, ok=False, error='Invalid pack.')
        self.exchange(['import', PATH], [(['import', PATH], START), (QUERY, failed)], failed)

    def test_initial_reply_timeout(self):
        self.exchange(['import', PATH], [(['import', PATH], None)],
                      dict(ok=False, error='Timed out waiting for import.'))

    def test_invalid_initial_reply(self):
        for reply in (b'', b'not JSON\n', b'{"ok":true}'):
            with self.subTest(reply=reply):
                self.exchange(['import', PATH], [(['import', PATH], reply)],
                              dict(ok=False, error='Invalid daemon response.'))

    def test_reply_timeout(self):
        self.exchange(['import', PATH], [(['import', PATH], START), (QUERY, None)],
                      dict(ok=False, error='Timed out waiting for import.'))

    def test_preserve_status_and_chooser(self):
        health = dict(ok=False, error='Audio unavailable.', importing=False, busy=False)
        self.exchange(['status', '--json'], [(['status'], health)], health)
        self.exchange(['import'], [(['import'], START)], START)


if __name__ == '__main__':
    unittest.main()
