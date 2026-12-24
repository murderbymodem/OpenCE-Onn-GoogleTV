"""The 32-bit app has Android's capacities (halo_port_capacity.h), not the
desktop's: a new one that the main project gives Android's 64-bit guest alone
(HALO_ARM64_GUEST) differs here until its condition is HALO_ANDROID_GUEST."""
from pathlib import Path
import shutil
import subprocess

import pytest

HEADER = Path(__file__).resolve().parents[1] / "port/linux/include/halo_port_capacity.h"


def capacities(*defines):
    compiler = shutil.which("clang") or shutil.which("cc")
    if not compiler:
        pytest.skip("a C compiler required")
    text = subprocess.run([compiler, "-E", "-dM", "-x", "c", *(f"-D{name}" for name in defines), str(HEADER)],
                          check=True, capture_output=True, text=True).stdout
    return {line for line in text.splitlines() if line.startswith("#define HALO_PORT_")}


def test_the_32_bit_app_has_androids():
    arm64 = capacities("HALO_ANDROID_GUEST", "HALO_ARM64_GUEST")
    assert capacities("HALO_ANDROID_GUEST", "HALO_ARM32_GUEST") == arm64
    assert arm64 != capacities()
