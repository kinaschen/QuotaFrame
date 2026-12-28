#!/usr/bin/env python3
"""Run target logic tests with upstream Unity on the host and render PBM previews."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    idf = Path(os.environ["IDF_PATH"])
    unity = idf / "components/unity/unity/src"
    target = ROOT / "firmware/targets/waveshare_epaper_154_v2"
    args.output_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ws154-host-") as work:
        work = Path(work)
        runner = work / "tests.cpp"
        runner.write_text('''#include "unity.h"
#include <vector>
struct Test { void (*run)(); const char *name; int line; };
std::vector<Test>& tests() { static std::vector<Test> value; return value; }
struct Register { Register(void (*run)(), const char *name, int line) {
    tests().push_back({run, name, line});
}};
#define JOIN_(a,b) a##b
#define JOIN(a,b) JOIN_(a,b)
#define TEST_CASE(name,tag) static void JOIN(test_,__LINE__)(); \\
    static Register JOIN(reg_,__LINE__)(JOIN(test_,__LINE__),name,__LINE__); \\
    static void JOIN(test_,__LINE__)()
extern "C" void setUp() {}
extern "C" void tearDown() {}
#include "test_panel.cpp"
int main() {
    UNITY_BEGIN();
    for (const auto &test : tests()) UnityDefaultTestRun(test.run, test.name, test.line);
    return UNITY_END();
}
''')
        includes = [f"-I{target / 'main'}", f"-I{ROOT / 'firmware/components/usage_core/include'}"]
        sources = [str(target / "main" / f"{name}.cpp")
                   for name in ("canvas", "panel_logic", "screens", "touch_logic")]
        sources.append(str(ROOT / "firmware/components/usage_core/src/usage_state.cpp"))
        unity_object = work / "unity.o"
        subprocess.run(["cc", "-c", str(unity / "unity.c"), f"-I{unity}", "-o", str(unity_object)], check=True)
        test_exe = work / "tests"
        subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *includes,
                        f"-I{unity}", f"-I{target / 'test_apps/logic/main'}", str(runner),
                        *sources, str(unity_object), "-o", str(test_exe)], check=True)
        subprocess.run([str(test_exe)], check=True)
        driver_runner = work / "driver_tests.cpp"
        driver_runner.write_text(runner.read_text().replace('"test_panel.cpp"', '"test_driver.cpp"'))
        driver_exe = work / "driver_tests"
        subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *includes,
                        f"-I{ROOT / 'tools/ws154/stubs'}", f"-I{ROOT / 'tools/ws154'}", f"-I{unity}",
                        str(driver_runner), str(target / "main/vendor/epaper.cpp"), str(unity_object),
                        "-o", str(driver_exe)], check=True)
        subprocess.run([str(driver_exe)], check=True)
        preview = work / "preview"
        subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *includes,
                        str(ROOT / "tools/ws154/render_preview.cpp"), *sources,
                        "-o", str(preview)], check=True)
        subprocess.run([str(preview), str(args.output_dir.resolve())], check=True)
        print(f"Previews: {args.output_dir}")


if __name__ == "__main__":
    main()
