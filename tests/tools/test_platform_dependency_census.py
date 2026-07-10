#!/usr/bin/env python3

import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


REPOSITORY_ROOT = Path(__file__).resolve().parents[2]
CHECKER = REPOSITORY_ROOT / "tools" / "check-platform-dependencies"
PYTHON = shutil.which("python3") or sys.executable


class PlatformDependencyCensusTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary_directory.cleanup)
        self.root = Path(self.temporary_directory.name) / "fixture"
        (self.root / "src" / "xrEngine").mkdir(parents=True)
        self.registry = self.root / "platform-dependencies.json"

    def write_registry(self, rows: list[dict[str, object]]) -> None:
        self.registry.write_text(
            json.dumps(
                {
                    "schema_version": 1,
                    "detector_version": 1,
                    "production_scope": {
                        "source_roots": ["src"],
                        "build_files": [],
                        "excluded_paths": [],
                    },
                    "rows": rows,
                }
            ),
            encoding="utf-8",
        )

    def run_checker(self) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [
                PYTHON,
                str(CHECKER),
                "--root",
                str(self.root),
                "--registry",
                str(self.registry),
                "--format",
                "json",
            ],
            text=True,
            capture_output=True,
            check=False,
        )

    def test_known_classified_dependency_passes_with_counted_summary(self) -> None:
        source = self.root / "src" / "xrEngine" / "runtime.cpp"
        source.write_text("#include <windows.h>\n", encoding="utf-8")
        self.write_registry(
            [
                {
                    "id": "portable-runtime",
                    "owner_module": "PlatformRuntime",
                    "current_classification": "Win32 platform header",
                    "target_disposition": "engine-owned-portable-adapter",
                    "rationale": "Keep platform policy behind a neutral engine contract.",
                    "evidence": ["XRA-72 synthetic fixture"],
                    "linear_owner": "XRA-73",
                    "observed": [
                        {
                            "detector": "platform-header",
                            "symbol": "windows.h",
                            "path": "src/xrEngine/runtime.cpp",
                            "count": 1,
                        }
                    ],
                }
            ]
        )

        result = self.run_checker()

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(
            json.loads(result.stdout),
            {
                "backend_native_exceptions": 0,
                "classified": 1,
                "out_of_bound": 0,
                "stale": 0,
                "total": 1,
                "unclassified": 0,
            },
        )

    def test_new_unclassified_dependency_fails_the_audit(self) -> None:
        source = self.root / "src" / "xrEngine" / "input.cpp"
        source.write_text("#include <dinput.h>\n", encoding="utf-8")
        self.write_registry([])

        result = self.run_checker()

        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertEqual(
            json.loads(result.stdout),
            {
                "backend_native_exceptions": 0,
                "classified": 0,
                "out_of_bound": 0,
                "stale": 0,
                "total": 1,
                "unclassified": 1,
            },
        )

    def test_backend_native_dependency_outside_reviewed_boundary_fails(self) -> None:
        backend = self.root / "src" / "Layers" / "xrRenderPC_R4" / "r4.cpp"
        backend.parent.mkdir(parents=True)
        backend.write_text("ID3D11Device* device;\n", encoding="utf-8")
        leak = self.root / "src" / "xrGame" / "renderer_leak.cpp"
        leak.parent.mkdir(parents=True)
        leak.write_text("ID3D11Device* leaked_device;\n", encoding="utf-8")
        self.write_registry(
            [
                {
                    "id": "r4-dx11-backend",
                    "owner_module": "xrRenderPC_R4",
                    "current_classification": "Direct3D 11 backend type",
                    "target_disposition": "backend-native-justified-exception",
                    "rationale": "R4 remains the Windows DX11 backend.",
                    "evidence": ["XRA-74 synthetic boundary fixture"],
                    "linear_owner": "XRA-74",
                    "exception": {
                        "detectors": ["direct3d-symbol"],
                        "boundary": ["src/Layers/xrRenderPC_R4"],
                        "scope": "R4 backend implementation only",
                        "justification": "DX11 objects are native R4 implementation details.",
                        "tests": ["XRA-74 backend boundary contract"],
                        "review": "XRA-74 acceptance review",
                    },
                    "observed": [
                        {
                            "detector": "direct3d-symbol",
                            "symbol": "ID3D11Device",
                            "path": "src/Layers/xrRenderPC_R4/r4.cpp",
                            "count": 1,
                        }
                    ],
                }
            ]
        )

        result = self.run_checker()

        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertEqual(
            json.loads(result.stdout),
            {
                "backend_native_exceptions": 1,
                "classified": 1,
                "out_of_bound": 1,
                "stale": 0,
                "total": 2,
                "unclassified": 1,
            },
        )


if __name__ == "__main__":
    unittest.main()
