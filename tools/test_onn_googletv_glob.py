"""OpenCE Onn GoogleTV's guest versions of the SDL functions that the map's
shader preload calls (port/android/guest/runtime/guest_sdl_onn_googletv.c),
compiled for this computer, with SDL's types stood in for."""
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "port/android/guest/runtime/guest_sdl_onn_googletv.c"


@pytest.fixture(scope="module")
def glob(tmp_path_factory):
    compiler = shutil.which("clang")
    if not compiler:
        pytest.skip("clang required")
    work = tmp_path_factory.mktemp("onn-googletv-glob")
    (work / "SDL3").mkdir()
    (work / "SDL3/SDL.h").write_text(
        "#include <stdint.h>\ntypedef uint64_t Uint64;\ntypedef uint32_t SDL_GlobFlags;\n")
    source = work / "glob.c"
    source.write_text(f'''
#define _GNU_SOURCE
#define HALO_ARM32_GUEST 1
#include "{SOURCE}"
#include <stdio.h>
int main(int argc, char **argv)
{{
    int count = -1, index;
    Uint64 first = SDL_GetPerformanceCounter();
    char **names = SDL_GlobDirectory(argv[1], argv[2], argc > 3, &count);
    if (SDL_GetPerformanceCounter() < first || SDL_GetPerformanceFrequency() != 1000000000ULL) return 3;
    if (!names) {{ puts("NULL"); return count != 0; }}
    for (index = 0; index < count; index++) puts(names[index]);
    if (names[count]) return 4;
    free(names);
    return 0;
}}
''')
    binary = work / "glob"
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Werror", f"-I{work}",
                    str(source), "-o", str(binary)], check=True)

    def run(*arguments):
        return sorted(subprocess.run([str(binary), *map(str, arguments)], check=True, capture_output=True,
                                     text=True).stdout.split())
    return run


def test_lists_of_one_driver(glob, tmp_path):
    lists = [f"0123-{index:016x}.list" for index in range(200)] + ["0123-ui.list"]
    for name in lists + ["0123.bin", "4567-aa.list", "0123-aa.list.old", "x0123-aa.list"]:
        (tmp_path / name).touch()
    assert glob(tmp_path, "0123-*.list") == sorted(lists)


def test_none_and_refused(glob, tmp_path):
    (tmp_path / "a.list").touch()
    assert glob(tmp_path, "b-*.list") == []
    assert glob(tmp_path, "a.list") == ["a.list"]
    # the parts around the * do not overlap
    assert glob(tmp_path, "a.li*.list") == []
    for refused in ("*.li*", "?.list", "*/*.list"):
        assert glob(tmp_path, refused) == ["NULL"]
    assert glob(tmp_path, "*.list", "flags") == ["NULL"]
    assert glob(tmp_path / "missing", "*") == ["NULL"]
