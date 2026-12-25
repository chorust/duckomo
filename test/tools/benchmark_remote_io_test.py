#!/usr/bin/env python3
import hashlib
import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location('benchmark_remote_io', ROOT / 'scripts/benchmark-remote-io.py')
bench = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(bench)

class BenchmarkRemoteIoTest(unittest.TestCase):
    def test_runtime_mapping_accepts_runtime_specific_extension(self):
        runtimes = bench.parse_runtime_specs(['v1.5.6=/bin/true|/tmp/ext156', 'v2.0.0=/bin/false|/tmp/ext200'])
        self.assertEqual(runtimes['v1.5.6'], {'cli': '/bin/true', 'extension': '/tmp/ext156'})
        self.assertEqual(runtimes['v2.0.0'], {'cli': '/bin/false', 'extension': '/tmp/ext200'})

    def test_query_profile_supports_both_engine_formats(self):
        self.assertEqual(bench.query_elapsed_ms({'latency': 0.125}), 125)
        self.assertEqual(bench.query_elapsed_ms({'query': {'total_time': 0.25}}), 250)

    def test_cli_flags_follow_runtime_capabilities(self):
        self.assertNotIn('-no-agent', bench.cli_command('/bin/duckdb-1.5', [], 'v1.5.6'))
        self.assertIn('-no-agent', bench.cli_command('/bin/duckdb-2.0', [], 'v2.0.0'))

    def test_resume_rejects_missing_or_changed_spatial_extension(self):
        script = ROOT / 'scripts/benchmark-remote-io.py'
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ext = root / 'duckomo.duckdb_extension'
            ext.write_bytes(b'duckomo-v2')
            spatial_a = root / 'spatial-a.duckdb_extension'
            spatial_a.write_bytes(b'spatial-a')
            spatial_b = root / 'spatial-b.duckdb_extension'
            spatial_b.write_bytes(b'spatial-b')
            out = root / 'prior.json'
            query_sha = hashlib.sha256(b"SELECT value FROM read_om('{object}') ORDER BY value").hexdigest()
            prior_run = {
                'runtime': 'default',
                'object_id': 'o',
                'query': 'full',
                'mode': 'async-on',
                'workers': 1,
                'repeat': 0,
                'memory_limit': '',
                'executor_threads': 4,
                'prefetch_batches': 1,
                'query_sha256': query_sha,
                'elapsed_ms': 1.0,
                'extension_sha256': hashlib.sha256(ext.read_bytes()).hexdigest(),
                'spatial_sha256': hashlib.sha256(spatial_a.read_bytes()).hexdigest(),
                'result_sha256': 'previous',
                'remote_io': {},
            }
            out.write_text(json.dumps({'schema_version': 1, 'runs': [prior_run]}))
            base_cmd = [
                sys.executable, str(script),
                '--extension', str(ext),
                '--object', 'o=http://127.0.0.1/example',
                '--modes', 'async-on', '--queries', 'full', '--workers', '1', '--repeats', '1',
                '--output', str(out), '--resume',
            ]
            # Matching spatial succeeds without re-running.
            ok = subprocess.run(base_cmd + ['--spatial', f'default={spatial_a}'], capture_output=True, text=True)
            self.assertEqual(ok.returncode, 0, ok.stderr)
            # Changed spatial is rejected.
            changed = subprocess.run(base_cmd + ['--spatial', f'default={spatial_b}'], capture_output=True, text=True)
            self.assertNotEqual(changed.returncode, 0)
            self.assertIn('spatial', changed.stderr.lower())
            # Missing spatial file is rejected.
            missing = subprocess.run(base_cmd + ['--spatial', f'default={root}/missing.ext'], capture_output=True, text=True)
            self.assertNotEqual(missing.returncode, 0)
            self.assertIn('not found', missing.stderr.lower())

if __name__ == '__main__':
    unittest.main()
