#!/usr/bin/env python3

import json
import os
from pathlib import Path
from datetime import datetime
import shutil
import signal
import subprocess
import sys
import tempfile
import textwrap
import time
from typing import Any
import unittest

REPOSITORY_ROOT = Path(__file__).resolve().parents[2]
LAUNCHER_SOURCE = REPOSITORY_ROOT / "tools" / "run-heavy"
PYTHON = shutil.which("python3") or "/usr/bin/python3"


class HeavyLauncherTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary_directory.cleanup)
        self.repository = Path(self.temporary_directory.name) / "repository"
        self.repository.mkdir()
        self.addCleanup(self.stop_test_scopes)
        subprocess.run(["git", "init", "--quiet", str(self.repository)], check=True)
        launcher = self.repository / "tools" / "run-heavy"
        launcher.parent.mkdir()
        shutil.copy2(LAUNCHER_SOURCE, launcher)
        subprocess.run(
            ["git", "-C", str(self.repository), "add", "tools/run-heavy"], check=True
        )
        subprocess.run(
            [
                "git",
                "-C",
                str(self.repository),
                "-c",
                "user.name=XRA-67 Test",
                "-c",
                "user.email=xra-67@example.invalid",
                "commit",
                "--quiet",
                "-m",
                "fixture",
            ],
            check=True,
        )
        self.launcher = launcher

    def stop_test_scopes(self) -> None:
        units: set[str] = set()
        log = self.repository / ".git" / "xray-heavy-operations.jsonl"
        if log.is_file():
            for line in log.read_text(encoding="utf-8").splitlines():
                try:
                    record = json.loads(line)
                except json.JSONDecodeError:
                    continue
                unit = record.get("scope_unit") if isinstance(record, dict) else None
                if isinstance(unit, str):
                    units.add(unit)
        runtime = self.repository / ".git" / "xray-heavy-runtime"
        if runtime.is_dir():
            for artifact in runtime.glob("*.json"):
                try:
                    record = json.loads(artifact.read_text(encoding="utf-8"))
                except (OSError, json.JSONDecodeError):
                    continue
                unit = record.get("scope_unit") if isinstance(record, dict) else None
                if isinstance(unit, str):
                    units.add(unit)
        systemctl = shutil.which("systemctl")
        if systemctl is None:
            return
        for unit in units:
            subprocess.run(
                [systemctl, "--user", "stop", unit],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=5,
                check=False,
            )
            subprocess.run(
                [systemctl, "--user", "reset-failed", unit],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=5,
                check=False,
            )

    def run_heavy(
        self,
        payload: list[str],
        *,
        input_text: str | None = None,
        env: dict[str, str] | None = None,
        cpu_quota_percent: int = 10,
        memory_max_bytes: int = 96 * 1024 * 1024,
        tasks_max: int = 64,
        tighten_limits: bool = True,
        timeout: float = 15,
    ) -> subprocess.CompletedProcess[str]:
        command = [str(self.launcher)]
        if tighten_limits:
            command.extend(
                [
                    "--cpu-quota-percent",
                    str(cpu_quota_percent),
                    "--memory-max-bytes",
                    str(memory_max_bytes),
                    "--tasks-max",
                    str(tasks_max),
                ]
            )
        command.extend(["--", *payload])
        return subprocess.run(
            command,
            cwd=self.repository,
            input=input_text,
            text=True,
            capture_output=True,
            env=env,
            timeout=timeout,
            check=False,
        )

    def heavy_command(self, payload: list[str]) -> list[str]:
        return [
            str(self.launcher),
            "--cpu-quota-percent",
            "10",
            "--memory-max-bytes",
            str(96 * 1024 * 1024),
            "--tasks-max",
            "64",
            "--",
            *payload,
        ]

    def records(self) -> list[dict[str, Any]]:
        log = self.repository / ".git" / "xray-heavy-operations.jsonl"
        return [json.loads(line) for line in log.read_text().splitlines()]

    def run_with_verification_fault(
        self, fault: str
    ) -> tuple[subprocess.CompletedProcess[str], Path, dict[str, Any]]:
        marker = self.repository / f"payload-ran-{fault}"
        environment = os.environ.copy()
        environment["XRAY_HEAVY_TEST_FAULT"] = fault
        result = self.run_heavy(
            [PYTHON, "-c", f"from pathlib import Path; Path({str(marker)!r}).touch()"],
            env=environment,
        )
        terminal = [
            record for record in self.records() if record["event"] == "terminal"
        ][-1]
        self.assertEqual(terminal.get("verification_test_fault"), fault)
        return result, marker, terminal

    def test_preserves_arguments_and_standard_streams_inside_bounded_scope(
        self,
    ) -> None:
        arguments = [
            "space value",
            "",
            'double " quote',
            "single ' quote",
            "$XRAY_MUST_NOT_EXPAND",
            ";touch never",
            "*?[abc]",
            "first line\nsecond line",
        ]
        payload = [
            PYTHON,
            "-c",
            (
                "import json, pathlib, sys; "
                "cgroup = pathlib.Path('/proc/self/cgroup').read_text().strip(); "
                "json.dump({'argv': sys.argv[1:], 'stdin': sys.stdin.read(), "
                "'cgroup': cgroup}, sys.stdout); "
                "sys.stderr.write('payload stderr\\n')"
            ),
            *arguments,
        ]

        result = self.run_heavy(payload, input_text="payload stdin\n")

        self.assertEqual(result.returncode, 0, result.stderr)
        observed = json.loads(result.stdout)
        self.assertEqual(observed["argv"], arguments)
        self.assertEqual(observed["stdin"], "payload stdin\n")
        self.assertRegex(observed["cgroup"], r"^0::/.+xray-heavy-[0-9a-f]+\.scope$")
        self.assertEqual(result.stderr, "payload stderr\n")

        records = self.records()
        self.assertEqual([record["event"] for record in records], ["start", "terminal"])
        self.assertEqual(records[0]["argv"], payload)
        self.assertEqual(records[1]["result"], {"exit_status": 0, "signal": None})

    def test_verifies_the_production_limits_and_accounting(self) -> None:
        result = self.run_heavy(["/usr/bin/true"], tighten_limits=False)

        self.assertEqual(result.returncode, 0, result.stderr)
        start, terminal = self.records()
        self.assertEqual(
            start["configured"],
            {
                "cpu_quota_percent": 400,
                "cpu_quota_period_usec": 100_000,
                "memory_max_bytes": 6_442_450_944,
                "memory_swap_max_bytes": 0,
                "tasks_max": 512,
                "accounting": {
                    "cpu": "cgroup-v2 cpu.stat",
                    "CPUAccounting": "yes",
                    "MemoryAccounting": "yes",
                    "IOAccounting": "yes",
                    "TasksAccounting": "yes",
                },
            },
        )
        self.assertEqual(start["verified"]["cpu_max"], "400000 100000")
        self.assertEqual(start["verified"]["memory.max"], 6_442_450_944)
        self.assertEqual(start["verified"]["memory.swap.max"], 0)
        self.assertEqual(start["verified"]["pids.max"], 512)
        self.assertEqual(start["verified"]["memory.oom.group"], 1)
        self.assertEqual(
            start["verified"]["accounting"]["cpu"]["source"],
            "cgroup-v2 cpu.stat",
        )
        self.assertEqual(
            set(start["verified"]["accounting"]["cpu"]["keys"]),
            {
                "usage_usec",
                "user_usec",
                "system_usec",
                "nr_periods",
                "nr_throttled",
                "throttled_usec",
            },
        )
        self.assertGreaterEqual(
            start["verified"]["accounting"]["cpu"]["systemd_cpu_usage_nsec"], 0
        )
        self.assertEqual(start["verified"]["accounting"]["memory"], "yes")
        self.assertEqual(start["verified"]["accounting"]["io"], "yes")
        self.assertEqual(start["verified"]["accounting"]["tasks"], "yes")
        self.assertEqual(terminal["started_at"], start["started_at"])
        self.assertIsInstance(terminal["accounting"]["cpu_stat"], dict)
        self.assertIsInstance(terminal["accounting"]["memory_events"], dict)
        self.assertEqual(start["schema_version"], 1)
        self.assertRegex(start["operation_id"], r"^[0-9a-f]{32}$")
        self.assertEqual(terminal["operation_id"], start["operation_id"])
        self.assertEqual(terminal["scope_unit"], start["scope_unit"])
        self.assertEqual(
            Path(start["verified"]["cgroup_path"]).name, start["scope_unit"]
        )
        self.assertEqual(start["working_directory"], str(self.repository))
        self.assertEqual(start["repository"]["root"], str(self.repository))
        self.assertEqual(
            start["repository"]["git_common_dir"], str(self.repository / ".git")
        )
        self.assertRegex(start["repository"]["revision"], r"^[0-9a-f]{40}$")
        self.assertFalse(start["repository"]["dirty"])
        self.assertGreater(start["caller_pid"], 1)
        self.assertGreater(start["launcher_pid"], 1)
        self.assertGreater(start["supervisor_pid"], 1)
        self.assertGreater(start["child_pid"], 1)
        self.assertFalse(start["command_started"])
        self.assertTrue(terminal["command_started"])
        self.assertIsNone(start["result"])
        self.assertIsNone(terminal["error"])
        self.assertLessEqual(
            datetime.fromisoformat(start["started_at"]),
            datetime.fromisoformat(terminal["ended_at"]),
        )
        self.assertGreater(terminal["duration_monotonic_ns"], 0)
        self.assertIn("memory_events_delta", terminal["accounting"])
        raw_log = (
            self.repository / ".git" / "xray-heavy-operations.jsonl"
        ).read_bytes()
        self.assertTrue(raw_log.endswith(b"\n"))
        self.assertEqual(raw_log.count(b"\n"), 2)

    def test_requests_and_records_the_cpu_accounting_property(self) -> None:
        fake_bin = self.repository / "recording-systemd"
        fake_bin.mkdir()
        recorded_arguments = self.repository / "systemd-run-arguments.json"
        wrapper = fake_bin / "systemd-run"
        wrapper.write_text(
            "#!/usr/bin/python3\n"
            "import json, os, pathlib, sys\n"
            "pathlib.Path(os.environ['XRAY_TEST_SYSTEMD_ARGV']).write_text(json.dumps(sys.argv[1:]))\n"
            "os.execv('/usr/bin/systemd-run', ['systemd-run', *sys.argv[1:]])\n",
            encoding="utf-8",
        )
        wrapper.chmod(0o755)
        environment = os.environ.copy()
        environment["PATH"] = f"{fake_bin}:/usr/bin"
        environment["XRAY_TEST_SYSTEMD_ARGV"] = str(recorded_arguments)

        result = self.run_heavy(["/usr/bin/true"], env=environment)

        self.assertEqual(result.returncode, 0, result.stderr)
        systemd_arguments = json.loads(recorded_arguments.read_text())
        self.assertIn("--property=CPUAccounting=yes", systemd_arguments)
        start = self.records()[0]
        self.assertEqual(start["configured"]["accounting"]["CPUAccounting"], "yes")
        self.assertEqual(start["configured"]["accounting"]["cpu"], "cgroup-v2 cpu.stat")

    def test_fails_closed_when_cpu_stat_accounting_is_malformed(self) -> None:
        result, marker, terminal = self.run_with_verification_fault(
            "malformed-cpu-accounting"
        )

        self.assertEqual(result.returncode, 70)
        self.assertFalse(marker.exists())
        self.assertIn("cpu.stat accounting is malformed", result.stderr)
        self.assertIn("cpu.stat accounting is malformed", terminal["error"])
        self.assertFalse(terminal["command_started"])
        self.assertGreater(terminal["supervisor_pid"], 1)

    def test_fails_closed_when_required_cpu_control_file_is_missing(self) -> None:
        result, marker, terminal = self.run_with_verification_fault("missing-cpu-max")

        self.assertEqual(result.returncode, 70)
        self.assertFalse(marker.exists())
        self.assertIn(
            "required cgroup control file is unavailable: cpu.max", result.stderr
        )
        self.assertIn(
            "required cgroup control file is unavailable: cpu.max", terminal["error"]
        )
        self.assertFalse(terminal["command_started"])
        self.assertGreater(terminal["supervisor_pid"], 1)

    def test_fails_closed_when_any_required_limit_is_wrong(self) -> None:
        cases = {
            "wrong-cpu-limit": "ineffective CPU quota",
            "wrong-memory-limit": "ineffective memory.max",
            "wrong-swap-limit": "ineffective memory.swap.max",
            "wrong-tasks-limit": "ineffective pids.max",
        }

        for fault, expected_error in cases.items():
            with self.subTest(fault=fault):
                result, marker, terminal = self.run_with_verification_fault(fault)
                self.assertEqual(result.returncode, 70)
                self.assertFalse(marker.exists())
                self.assertIn(expected_error, result.stderr)
                self.assertIn(expected_error, terminal["error"])
                self.assertFalse(terminal["command_started"])
                self.assertGreater(terminal["supervisor_pid"], 1)
                self.assertEqual(terminal["verification_test_fault"], fault)

    def test_fails_closed_when_required_accounting_is_disabled(self) -> None:
        cases = {
            "disabled-systemd-cpu-accounting": "systemd CPU accounting is ineffective",
            "disabled-memory-accounting": "MemoryAccounting is not effectively enabled",
            "disabled-io-accounting": "IOAccounting is not effectively enabled",
            "disabled-tasks-accounting": "TasksAccounting is not effectively enabled",
        }

        for fault, expected_error in cases.items():
            with self.subTest(fault=fault):
                result, marker, terminal = self.run_with_verification_fault(fault)
                self.assertEqual(result.returncode, 70)
                self.assertFalse(marker.exists())
                self.assertIn(expected_error, result.stderr)
                self.assertIn(expected_error, terminal["error"])
                self.assertFalse(terminal["command_started"])
                self.assertGreater(terminal["supervisor_pid"], 1)
                self.assertEqual(terminal["verification_test_fault"], fault)

    def test_fails_closed_when_oom_group_cannot_be_made_effective(self) -> None:
        cases = {
            "unwritable-oom-group": "cannot enable whole-group OOM handling",
            "ineffective-oom-group": "memory.oom.group did not become effective",
        }

        for fault, expected_error in cases.items():
            with self.subTest(fault=fault):
                result, marker, terminal = self.run_with_verification_fault(fault)
                self.assertEqual(result.returncode, 70)
                self.assertFalse(marker.exists())
                self.assertIn(expected_error, result.stderr)
                self.assertIn(expected_error, terminal["error"])
                self.assertFalse(terminal["command_started"])
                self.assertGreater(terminal["supervisor_pid"], 1)
                self.assertEqual(terminal["verification_test_fault"], fault)

    def test_distinguishes_numeric_exit_from_terminating_signal(self) -> None:
        numeric = self.run_heavy([PYTHON, "-c", "raise SystemExit(143)"])
        terminated = self.run_heavy(
            [
                PYTHON,
                "-c",
                "import os, signal; os.kill(os.getpid(), signal.SIGTERM)",
            ]
        )

        self.assertEqual(numeric.returncode, 143, numeric.stderr)
        self.assertEqual(terminated.returncode, -signal.SIGTERM, terminated.stderr)
        terminals = [
            record for record in self.records() if record["event"] == "terminal"
        ]
        self.assertEqual(
            [terminal["result"] for terminal in terminals],
            [
                {"exit_status": 143, "signal": None},
                {"exit_status": None, "signal": signal.SIGTERM},
            ],
        )

    def test_contains_and_reaps_child_grandchild_thread_and_daemon(self) -> None:
        probe = self.repository / "tree_probe.py"
        report = self.repository / "tree_report.jsonl"
        probe.write_text(
            textwrap.dedent("""
                import json
                import os
                from pathlib import Path
                import subprocess
                import sys
                import threading
                import time

                report = Path(sys.argv[1])
                role = sys.argv[2]

                def record(name):
                    value = {
                        "role": name,
                        "pid": os.getpid(),
                        "cgroup": Path("/proc/thread-self/cgroup").read_text().strip(),
                    }
                    descriptor = os.open(report, os.O_APPEND | os.O_CREAT | os.O_WRONLY, 0o600)
                    try:
                        os.write(descriptor, (json.dumps(value) + "\\n").encode())
                    finally:
                        os.close(descriptor)

                record(role)
                if role == "main":
                    thread = threading.Thread(target=record, args=("thread",))
                    thread.start()
                    thread.join()
                    subprocess.Popen([sys.executable, __file__, str(report), "child"])
                elif role == "child":
                    subprocess.Popen(
                        [sys.executable, __file__, str(report), "daemon"],
                        start_new_session=True,
                    )
                elif role == "daemon":
                    time.sleep(0.25)
                """),
            encoding="utf-8",
        )

        result = self.run_heavy([PYTHON, str(probe), str(report), "main"])

        self.assertEqual(result.returncode, 0, result.stderr)
        observed = [json.loads(line) for line in report.read_text().splitlines()]
        self.assertEqual(
            {entry["role"] for entry in observed},
            {"main", "thread", "child", "daemon"},
        )
        self.assertEqual(len({entry["cgroup"] for entry in observed}), 1)
        cgroup = observed[0]["cgroup"].split("::", 1)[1]
        self.assertFalse((Path("/sys/fs/cgroup") / cgroup.lstrip("/")).exists())

    def test_cancellation_terminates_the_entire_scope_and_is_propagated(self) -> None:
        probe = self.repository / "cancel_probe.py"
        report = self.repository / "cancel_report.jsonl"
        probe.write_text(
            textwrap.dedent("""
                import json
                import os
                from pathlib import Path
                import subprocess
                import sys
                import time

                report = Path(sys.argv[1])
                role = sys.argv[2]
                value = {
                    "role": role,
                    "pid": os.getpid(),
                    "cgroup": Path("/proc/self/cgroup").read_text().strip(),
                }
                descriptor = os.open(report, os.O_APPEND | os.O_CREAT | os.O_WRONLY, 0o600)
                try:
                    os.write(descriptor, (json.dumps(value) + "\\n").encode())
                finally:
                    os.close(descriptor)
                if role == "main":
                    subprocess.Popen([sys.executable, __file__, str(report), "child"])
                elif role == "child":
                    subprocess.Popen(
                        [sys.executable, __file__, str(report), "daemon"],
                        start_new_session=True,
                    )
                while True:
                    time.sleep(1)
                """),
            encoding="utf-8",
        )
        process = subprocess.Popen(
            self.heavy_command([PYTHON, str(probe), str(report), "main"]),
            cwd=self.repository,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        observed: list[dict[str, Any]] = []
        cgroup_path: Path | None = None
        try:
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                if report.exists():
                    observed = [
                        json.loads(line) for line in report.read_text().splitlines()
                    ]
                    if {entry["role"] for entry in observed} == {
                        "main",
                        "child",
                        "daemon",
                    }:
                        break
                time.sleep(0.02)
            else:
                self.fail("payload tree did not become ready")
            cgroup = str(observed[0]["cgroup"]).split("::", 1)[1]
            cgroup_path = Path("/sys/fs/cgroup") / cgroup.lstrip("/")
            process.send_signal(signal.SIGTERM)
            stdout, stderr = process.communicate(timeout=5)
        finally:
            if process.poll() is None:
                process.kill()
                process.communicate()
            if cgroup_path is not None and cgroup_path.exists():
                unit = cgroup_path.name
                subprocess.run(
                    ["systemctl", "--user", "stop", unit],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    check=False,
                )

        self.assertEqual(process.returncode, -signal.SIGTERM, stderr)
        self.assertEqual(stdout, "")
        self.assertFalse(cgroup_path.exists())
        for entry in observed:
            self.assertFalse(Path(f"/proc/{entry['pid']}").exists())
        terminal = [
            record for record in self.records() if record["event"] == "terminal"
        ][0]
        self.assertEqual(
            terminal["result"], {"exit_status": None, "signal": signal.SIGTERM}
        )

    def test_cancellation_during_scope_startup_is_not_lost(self) -> None:
        fake_bin = self.repository / "delayed-systemd"
        fake_bin.mkdir()
        ready = self.repository / "systemd-wrapper-ready"
        wrapper = fake_bin / "systemd-run"
        wrapper.write_text(
            "#!/usr/bin/python3\n"
            "import os, pathlib, time\n"
            "pathlib.Path(os.environ['XRAY_TEST_SYSTEMD_READY']).touch()\n"
            "time.sleep(0.4)\n"
            "os.execv('/usr/bin/systemd-run', ['systemd-run', *os.sys.argv[1:]])\n",
            encoding="utf-8",
        )
        wrapper.chmod(0o755)
        environment = os.environ.copy()
        environment["PATH"] = f"{fake_bin}:/usr/bin"
        environment["XRAY_TEST_SYSTEMD_READY"] = str(ready)
        process = subprocess.Popen(
            self.heavy_command(["/usr/bin/sleep", "30"]),
            cwd=self.repository,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            env=environment,
        )
        try:
            deadline = time.monotonic() + 3
            while not ready.exists() and time.monotonic() < deadline:
                time.sleep(0.01)
            self.assertTrue(ready.exists(), "delayed systemd wrapper did not start")
            time.sleep(0.05)
            process.send_signal(signal.SIGTERM)
            _stdout, stderr = process.communicate(timeout=5)
        finally:
            if process.poll() is None:
                process.kill()
                process.communicate()

        self.assertEqual(process.returncode, -signal.SIGTERM, stderr)
        terminal = [
            record for record in self.records() if record["event"] == "terminal"
        ][0]
        self.assertEqual(
            terminal["result"], {"exit_status": None, "signal": signal.SIGTERM}
        )

    def test_fails_closed_before_payload_when_scope_limits_are_ineffective(
        self,
    ) -> None:
        fake_bin = self.repository / "fake-bin"
        fake_bin.mkdir()
        fake_systemd_run = fake_bin / "systemd-run"
        fake_systemd_run.write_text(
            "#!/usr/bin/python3\n"
            "import os, sys\n"
            "separator = sys.argv.index('--')\n"
            "command = sys.argv[separator + 1:]\n"
            "os.execv(command[0], command)\n",
            encoding="utf-8",
        )
        fake_systemd_run.chmod(0o755)
        marker = self.repository / "payload-ran"
        environment = os.environ.copy()
        environment["PATH"] = f"{fake_bin}:/usr/bin"

        result = self.run_heavy(
            [PYTHON, "-c", f"from pathlib import Path; Path({str(marker)!r}).touch()"],
            env=environment,
        )

        self.assertEqual(result.returncode, 70)
        self.assertFalse(marker.exists())
        self.assertIn("process is not in expected scope", result.stderr)
        records = self.records()
        self.assertEqual(len(records), 1)
        self.assertEqual(records[0]["event"], "terminal")
        self.assertFalse(records[0]["command_started"])
        self.assertIsNone(records[0]["verified"])

    def test_preserves_binary_standard_streams(self) -> None:
        input_bytes = b"\x00\xffstdin\n"
        result = subprocess.run(
            self.heavy_command(
                [
                    PYTHON,
                    "-c",
                    (
                        "import sys; data = sys.stdin.buffer.read(); "
                        "sys.stdout.buffer.write(data + b'\\x80stdout'); "
                        "sys.stderr.buffer.write(b'\\x81stderr\\x00')"
                    ),
                ]
            ),
            cwd=self.repository,
            input=input_bytes,
            capture_output=True,
            timeout=15,
            check=False,
        )

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, input_bytes + b"\x80stdout")
        self.assertEqual(result.stderr, b"\x81stderr\x00")

    def test_tiny_cpu_limit_produces_throttling_evidence(self) -> None:
        result = self.run_heavy(
            [
                PYTHON,
                "-c",
                (
                    "import time; end = time.monotonic() + 0.7; value = 0; "
                    "\nwhile time.monotonic() < end: value += 1"
                ),
            ],
            cpu_quota_percent=5,
        )

        self.assertEqual(result.returncode, 0, result.stderr)
        terminal = [
            record for record in self.records() if record["event"] == "terminal"
        ][0]
        self.assertEqual(terminal["configured"]["cpu_quota_percent"], 5)
        cpu_delta = terminal["accounting"]["cpu_stat_delta"]
        self.assertGreater(cpu_delta["nr_throttled"], 0)
        self.assertGreater(cpu_delta["throttled_usec"], 0)

    def test_tiny_memory_limit_kills_the_whole_group_and_records_oom(self) -> None:
        probe = self.repository / "oom_probe.py"
        sentinel = self.repository / "oom_sentinel_pid"
        probe.write_text(
            textwrap.dedent("""
                import os
                from pathlib import Path
                import subprocess
                import sys
                import time

                sentinel = Path(sys.argv[1])
                if sys.argv[2] == "sentinel":
                    sentinel.write_text(str(os.getpid()))
                    while True:
                        time.sleep(1)
                subprocess.Popen([sys.executable, __file__, str(sentinel), "sentinel"])
                deadline = time.monotonic() + 3
                while not sentinel.exists() and time.monotonic() < deadline:
                    time.sleep(0.01)
                allocations = []
                while True:
                    block = bytearray(8 * 1024 * 1024)
                    for offset in range(0, len(block), 4096):
                        block[offset] = 1
                    allocations.append(block)
                """),
            encoding="utf-8",
        )

        result = self.run_heavy(
            [PYTHON, str(probe), str(sentinel), "allocator"],
            memory_max_bytes=96 * 1024 * 1024,
            timeout=15,
        )

        self.assertEqual(result.returncode, -signal.SIGKILL, result.stderr)
        sentinel_pid = int(sentinel.read_text())
        sentinel_process = Path(f"/proc/{sentinel_pid}")
        deadline = time.monotonic() + 2
        while sentinel_process.exists() and time.monotonic() < deadline:
            time.sleep(0.01)
        self.assertFalse(sentinel_process.exists())
        start, terminal = self.records()
        self.assertEqual(terminal["writer"], "launcher-oom-watcher")
        self.assertEqual(
            terminal["result"], {"exit_status": None, "signal": signal.SIGKILL}
        )
        self.assertEqual(
            terminal["accounting"]["systemd_postmortem"]["Result"], "oom-kill"
        )
        self.assertEqual(
            terminal["accounting"]["systemd_postmortem"]["OOMPolicy"], "kill"
        )
        self.assertEqual(
            int(terminal["accounting"]["systemd_postmortem"]["MemoryPeak"]),
            96 * 1024 * 1024,
        )
        self.assertGreater(
            terminal["ended_monotonic_ns"], start["started_monotonic_ns"]
        )
        self.assertEqual(
            terminal["duration_monotonic_ns"],
            terminal["ended_monotonic_ns"] - start["started_monotonic_ns"],
        )

    def test_rejects_test_limits_that_would_relax_the_production_envelope(self) -> None:
        marker = self.repository / "relaxed-payload-ran"
        payload = [
            PYTHON,
            "-c",
            f"from pathlib import Path; Path({str(marker)!r}).touch()",
        ]
        invalid_options = [
            ["--cpu-quota-percent", "401"],
            ["--memory-max-bytes", str(6 * 1024 * 1024 * 1024 + 1)],
            ["--tasks-max", "513"],
        ]

        results = []
        for option in invalid_options:
            results.append(
                subprocess.run(
                    [str(self.launcher), *option, "--", *payload],
                    cwd=self.repository,
                    text=True,
                    capture_output=True,
                    timeout=5,
                    check=False,
                )
            )

        self.assertEqual([result.returncode for result in results], [70, 70, 70])
        self.assertFalse(marker.exists())
        records = self.records()
        self.assertEqual(len(records), 3)
        self.assertTrue(all(record["event"] == "terminal" for record in records))
        self.assertTrue(all(not record["command_started"] for record in records))

    def test_fails_closed_when_user_scope_launcher_is_unavailable(self) -> None:
        fake_bin = self.repository / "host-tools"
        fake_bin.mkdir()
        for name in ("git", "python3", "systemctl"):
            target = shutil.which(name)
            if target is None:
                self.fail(f"required test host command is unavailable: {name}")
            (fake_bin / name).symlink_to(target)
        marker = self.repository / "missing-systemd-payload-ran"
        environment = os.environ.copy()
        environment["PATH"] = str(fake_bin)

        result = self.run_heavy(
            [PYTHON, "-c", f"from pathlib import Path; Path({str(marker)!r}).touch()"],
            env=environment,
        )

        self.assertEqual(result.returncode, 70)
        self.assertFalse(marker.exists())
        self.assertIn(
            "required host command is unavailable: systemd-run", result.stderr
        )
        records = self.records()
        self.assertEqual(len(records), 1)
        self.assertEqual(records[0]["writer"], "launcher")
        self.assertFalse(records[0]["command_started"])

    def test_fails_closed_when_user_manager_is_unavailable(self) -> None:
        fake_bin = self.repository / "unavailable-user-manager"
        fake_bin.mkdir()
        fake_systemd_run = fake_bin / "systemd-run"
        fake_systemd_run.write_text(
            "#!/usr/bin/python3\n"
            "import sys\n"
            "sys.stderr.write('Failed to connect to user manager bus\\n')\n"
            "raise SystemExit(1)\n",
            encoding="utf-8",
        )
        fake_systemd_run.chmod(0o755)
        marker = self.repository / "unavailable-manager-payload-ran"
        environment = os.environ.copy()
        environment["PATH"] = f"{fake_bin}:/usr/bin"

        result = self.run_heavy(
            [PYTHON, "-c", f"from pathlib import Path; Path({str(marker)!r}).touch()"],
            env=environment,
        )

        self.assertEqual(result.returncode, 70)
        self.assertFalse(marker.exists())
        self.assertIn("Failed to connect to user manager bus", result.stderr)
        self.assertIn("scope failed before supervisor start (status 1)", result.stderr)
        records = self.records()
        self.assertEqual(len(records), 1)
        self.assertEqual(records[0]["writer"], "launcher")
        self.assertFalse(records[0]["command_started"])
        self.assertIsNone(records[0]["supervisor_pid"])
        self.assertIn(
            "scope failed before supervisor start (status 1)", records[0]["error"]
        )


if __name__ == "__main__":
    unittest.main()
