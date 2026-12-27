#!/usr/bin/env python3
"""Parity gap tool: which pinned AVM reference functions have no counterpart?

Inventories function DEFINITIONS in the pinned AVM v1.0.0 encoder/common
source surface and compares their names with function definitions in this
project's src/ tree. It is a locator, not a proof of absence: renamed,
inlined or rewritten equivalents do not name-match.

Commands:
  scan       scan the real tree and optionally write a JSON report
  selftest   synthetic fixtures proving extraction and matching work
  benchmark  time repeated scans of the real tree
"""
from __future__ import annotations

import argparse
import bisect
import json
import re
import statistics
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_AVM = REPO_ROOT / "third_party" / "avm"
DEFAULT_SRC = REPO_ROOT / "src"
DEFAULT_OUT = REPO_ROOT / "build" / "reports" / "parity_gap.json"
REFERENCE_AREAS = ("av2/encoder", "av2/common")
EXCLUDED_DIRS = {"x86", "arm", "mips", "ppc"}
SOURCE_EXTS = {".c", ".h", ".cc", ".cpp", ".hpp"}
CONTROL_WORDS = {
    "if", "else", "for", "while", "do", "switch", "case", "return", "catch",
    "sizeof", "alignof", "decltype", "defined", "static_assert", "offsetof",
    "__attribute__", "__declspec", "_Pragma", "typeof", "__typeof__",
}


@dataclass(frozen=True)
class FunctionDef:
    name: str
    file: str
    line: int
    area: str


def _blank_span(text: str, start: int, end: int) -> str:
    """Replace text[start:end] with spaces, preserving newlines."""
    chunk = text[start:end]
    replaced = "".join("\n" if ch == "\n" else " " for ch in chunk)
    return text[:start] + replaced + text[end:]


def preprocess_source(text: str) -> str:
    """Remove extern-C braces, preprocessor lines, comments and literals.

    Length and newlines are preserved so character offsets map to the original
    line numbers.
    """
    # Make `extern "C" {` transparent: blank the whole token including '{'.
    text = re.sub(r'extern\s+"C"\s*\{', lambda m: " " * len(m.group(0)), text)
    # Make namespace blocks transparent too (project code is in namespace
    # av2vk; AVM is plain C and has none). Closing braces at depth 0 are
    # ignored by the scanner.
    text = re.sub(r'\bnamespace\s+[A-Za-z_]\w*\s*\{',
                   lambda m: " " * len(m.group(0)), text)
    text = re.sub(r'\bnamespace\s*\{', lambda m: " " * len(m.group(0)), text)

    # Blank preprocessor directives, including backslash continuations.
    lines = text.split("\n")
    continuing = False
    for idx, line in enumerate(lines):
        if continuing or line.lstrip().startswith("#"):
            continuing = line.rstrip().endswith("\\")
            lines[idx] = " " * len(line)
    text = "\n".join(lines)

    out: List[str] = []
    i = 0
    n = len(text)
    state = "code"
    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state == "code":
            if ch == "/" and nxt == "/":
                out.append("  ")
                i += 2
                state = "line"
            elif ch == "/" and nxt == "*":
                out.append("  ")
                i += 2
                state = "block"
            elif ch == '"':
                out.append(" ")
                i += 1
                state = "str"
            elif ch == "'":
                out.append(" ")
                i += 1
                state = "char"
            else:
                out.append(ch)
                i += 1
        elif state == "line":
            if ch == "\n":
                out.append("\n")
                state = "code"
            else:
                out.append(" ")
            i += 1
        elif state == "block":
            if ch == "*" and nxt == "/":
                out.append("  ")
                i += 2
                state = "code"
            else:
                out.append("\n" if ch == "\n" else " ")
                i += 1
        elif state == "str":
            if ch == "\\" and i + 1 < n:
                out.append("  ")
                i += 2
            elif ch == '"':
                out.append(" ")
                i += 1
                state = "code"
            else:
                out.append("\n" if ch == "\n" else " ")
                i += 1
        else:  # char literal
            if ch == "\\" and i + 1 < n:
                out.append("  ")
                i += 2
            elif ch == "'":
                out.append(" ")
                i += 1
                state = "code"
            else:
                out.append("\n" if ch == "\n" else " ")
                i += 1
    return "".join(out)


def is_ident_start(ch: str) -> bool:
    return ch.isalpha() or ch == "_"


def is_ident_char(ch: str) -> bool:
    return ch.isalnum() or ch == "_"


def extract_functions_from_text(text: str, file_label: str, area: str) -> List[FunctionDef]:
    cleaned = preprocess_source(text)
    line_starts = [0]
    for m in re.finditer("\n", cleaned):
        line_starts.append(m.end())

    def line_of(pos: int) -> int:
        return bisect.bisect_right(line_starts, pos)

    defs: List[FunctionDef] = []
    i = 0
    n = len(cleaned)
    depth = 0
    while i < n:
        ch = cleaned[i]
        if ch == "{":
            depth += 1
            i += 1
            continue
        if ch == "}":
            depth -= 1
            if depth < 0:
                depth = 0
            i += 1
            continue
        if depth != 0 or not is_ident_start(ch):
            i += 1
            continue

        j = i + 1
        while j < n and is_ident_char(cleaned[j]):
            j += 1
        name = cleaned[i:j]
        k = j
        while k < n and cleaned[k] in " \t\r\n":
            k += 1
        if k >= n or cleaned[k] != "(" or name in CONTROL_WORDS:
            i = j
            continue

        # Match the parameter list.
        p = k + 1
        paren_depth = 1
        while p < n and paren_depth > 0:
            if cleaned[p] == "(":
                paren_depth += 1
            elif cleaned[p] == ")":
                paren_depth -= 1
            p += 1
        if paren_depth != 0:
            i = j
            continue

        # Skip trailing qualifiers before the body.
        q = p
        while True:
            while q < n and cleaned[q] in " \t\r\n":
                q += 1
            m = re.match(r"(const|noexcept|override|final|volatile)\b", cleaned[q:])
            if m:
                q += len(m.group(0))
                continue
            break
        if q < n and cleaned[q] == "{":
            defs.append(FunctionDef(name=name, file=file_label, line=line_of(i), area=area))
            depth = 1
            i = q + 1
            continue
        # Constructor initializer list: `Ctor(...) : member(...) { ... }`.
        # Skip the initializer expressions so members are not mistaken for
        # function definitions, then enter the constructor body.
        if q < n and cleaned[q] == ":" and (q + 1 >= n or cleaned[q + 1] != ":"):
            r = q + 1
            brace = -1
            while r < n and cleaned[r] != ";":
                if cleaned[r] == "{":
                    brace = r
                    break
                r += 1
            if brace >= 0:
                defs.append(FunctionDef(name=name, file=file_label, line=line_of(i), area=area))
                depth = 1
                i = brace + 1
                continue
        i = j
    return defs


def iter_source_files(root: Path, exclude_dirs: Set[str]) -> List[Path]:
    files: List[Path] = []
    if not root.is_dir():
        return files
    for p in root.rglob("*"):
        if not p.is_file() or p.suffix.lower() not in SOURCE_EXTS:
            continue
        rel_parts = p.relative_to(root).parts[:-1]
        if any(part in exclude_dirs for part in rel_parts):
            continue
        files.append(p)
    return sorted(files)


def inventory_tree(root: Path, exclude_dirs: Set[str], area_fn) -> Tuple[List[FunctionDef], List[str]]:
    files = iter_source_files(root, exclude_dirs)
    defs: List[FunctionDef] = []
    file_labels: List[str] = []
    for p in files:
        rel = p.relative_to(root).as_posix()
        file_labels.append(rel)
        try:
            text = p.read_text(encoding="utf-8", errors="replace")
        except OSError as exc:
            raise RuntimeError("cannot read %s: %s" % (p, exc))
        defs.extend(extract_functions_from_text(text, rel, area_fn(rel)))
    return defs, file_labels


def reference_area(rel: str) -> str:
    for area in REFERENCE_AREAS:
        if rel == area or rel.startswith(area + "/"):
            return area
    return "other"


def scan(avm_root: Path, src_root: Path) -> dict:
    t0 = time.perf_counter()
    ref_defs: List[FunctionDef] = []
    ref_files: List[str] = []
    areas: Dict[str, dict] = {}
    for area in REFERENCE_AREAS:
        area_root = avm_root / area
        defs, files = inventory_tree(area_root, EXCLUDED_DIRS, lambda _rel, a=area: a)
        ref_defs.extend(defs)
        ref_files.extend("%s/%s" % (area, f) for f in files)
        areas[area] = {
            "files": len(files),
            "functions": len(defs),
            "unique_names": len({d.name for d in defs}),
        }

    project_defs, project_files = inventory_tree(src_root, set(), lambda _rel: "src")
    project_names = {d.name for d in project_defs}

    ref_names = {d.name for d in ref_defs}
    matched_names = sorted(ref_names & project_names)
    unmatched_names = sorted(ref_names - project_names)
    matched_set = set(matched_names)

    matched_defs = [d for d in ref_defs if d.name in matched_set]
    unmatched_defs = [d for d in ref_defs if d.name not in matched_set]

    def as_dict(d: FunctionDef) -> dict:
        return {"name": d.name, "file": d.file, "line": d.line, "area": d.area}

    elapsed_ms = (time.perf_counter() - t0) * 1000.0
    return {
        "schema": "av2vk-parity-gap/1",
        "reference": {
            "root": "third_party/avm",
            "commit": "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d",
            "tag": "v1.0.0",
            "areas": list(REFERENCE_AREAS),
            "excluded_dirs": sorted(EXCLUDED_DIRS),
        },
        "match_rule": "exact function name, definition in project src/",
        "reference_files": len(ref_files),
        "reference_functions": len(ref_defs),
        "reference_unique_names": len(ref_names),
        "project_files": len(project_files),
        "project_functions": len(project_defs),
        "project_unique_names": len({d.name for d in project_defs}),
        "matched_unique_names": len(matched_names),
        "unmatched_unique_names": len(unmatched_names),
        "areas": areas,
        "matched_names": matched_names,
        "matched": [as_dict(d) for d in matched_defs],
        "gap_functions": [as_dict(d) for d in unmatched_defs],
        "project_function_names": sorted({d.name for d in project_defs}),
        "limits": [
            "Unmatched means no exact name match in project src/; it is a lower bound on ported functions because renamed, shortened, inlined or rewritten equivalents are not detected.",
            "Function extraction is a brace-tracking heuristic, not a compiler AST; macros and preprocessor conditionals other than extern-C blocks are not evaluated.",
            "This tool is a locator, not a gate and not proof of absence.",
        ],
        "elapsed_ms": elapsed_ms,
    }


def print_summary(report: dict, out_path: Optional[Path]) -> None:
    print("PARITY GAP: AV2 project src/ vs pinned AVM %s (%s)"
          % (report["reference"]["tag"], report["reference"]["commit"]))
    print("reference areas: %s (excluded dirs: %s)"
          % (", ".join(report["reference"]["areas"]),
             ", ".join(report["reference"]["excluded_dirs"])))
    for area in report["reference"]["areas"]:
        a = report["areas"][area]
        print("  area %-12s files=%d functions=%d unique_names=%d"
              % (area, a["files"], a["functions"], a["unique_names"]))
    print("reference: files=%d functions=%d unique_names=%d"
          % (report["reference_files"], report["reference_functions"],
             report["reference_unique_names"]))
    print("project:   files=%d functions=%d unique_names=%d"
          % (report["project_files"], report["project_functions"],
             report["project_unique_names"]))
    print("matched unique names=%d; unmatched unique names=%d"
          % (report["matched_unique_names"], report["unmatched_unique_names"]))
    print("elapsed_ms=%.2f" % report["elapsed_ms"])
    if report["matched_names"]:
        print("matched names: %s" % ", ".join(report["matched_names"][:20]))
    if out_path is not None:
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print("report written: %s" % out_path)


def run_selftest() -> int:
    with tempfile.TemporaryDirectory(prefix="av2vk_parity_selftest_") as td:
        root = Path(td)
        avm = root / "avm"
        src = root / "src"
        (avm / "av2" / "encoder" / "x86").mkdir(parents=True)
        (avm / "av2" / "common").mkdir(parents=True)
        (src / "l9_demo").mkdir(parents=True)
        (avm / "av2" / "encoder" / "sample.c").write_text(
            '''/*
 * int avm_in_comment(void) { return 0; }
 */
#ifdef __cplusplus
extern "C" {
#endif
int avm_alpha(int x);
int avm_alpha(int x) { return x + 1; }
static INLINE void avm_beta(int *p) { *p = 0; }
static int avm_multiline(int a, int (*cb)(int),
                          int b) {
  return cb(a) + b;
}
const char *avm_string = "int avm_in_string(void) { }";
#ifdef __cplusplus
}
#endif
''', encoding="ascii")
        (avm / "av2" / "encoder" / "x86" / "simd.c").write_text(
            "void avm_simd_only(void) {}\n", encoding="ascii")
        (avm / "av2" / "common" / "shared.h").write_text(
            '''#ifdef __cplusplus
extern "C" {
#endif
static INLINE int get_ref_frame(int index) { return index; }
#ifdef __cplusplus
}
#endif
''', encoding="ascii")
        (src / "l9_demo" / "port.cc").write_text(
            '''namespace av2vk {
int avm_alpha(int x) { return x + 1; }
int GetSomethingElse(void) { return 0; }
}  // namespace av2vk
''', encoding="ascii")

        report = scan(avm, src)
        expected_ref = {"avm_alpha", "avm_beta", "avm_multiline", "get_ref_frame"}
        got = set(report["project_function_names"])
        if got != {"avm_alpha", "GetSomethingElse"}:
            print("SELFTEST FAIL: project names %s" % sorted(got))
            return 1
        if report["matched_names"] != ["avm_alpha"]:
            print("SELFTEST FAIL: matched %s" % report["matched_names"])
            return 1
        if report["reference_unique_names"] != len(expected_ref):
            print("SELFTEST FAIL: reference unique names=%d expected=%d"
                  % (report["reference_unique_names"], len(expected_ref)))
            return 1
        gap_names = {g["name"] for g in report["gap_functions"]}
        if gap_names != {"avm_beta", "avm_multiline", "get_ref_frame"}:
            print("SELFTEST FAIL: gap %s" % sorted(gap_names))
            return 1
        if any(g["name"] == "avm_simd_only" for g in report["gap_functions"]):
            print("SELFTEST FAIL: excluded x86 directory was scanned")
            return 1
        for banned in ("avm_in_comment", "avm_in_string"):
            if banned in {g["name"] for g in report["gap_functions"]}:
                print("SELFTEST FAIL: %s extracted from comment/string" % banned)
                return 1
        if report["project_functions"] != 2:
            print("SELFTEST FAIL: project function count=%d" % report["project_functions"])
            return 1
        # Tamper: remove the project counterpart and ensure the gap reappears.
        (src / "l9_demo" / "port.cc").write_text("int Nothing(void) { return 0; }\n",
                                                 encoding="ascii")
        report2 = scan(avm, src)
        if report2["matched_unique_names"] != 0 or "avm_alpha" not in {
            g["name"] for g in report2["gap_functions"]
        }:
            print("SELFTEST FAIL: tampered project tree did not change matching")
            return 1
        print("selftest reference unique names=%d matched=%d gap=%d"
              % (report["reference_unique_names"], report["matched_unique_names"],
                 report["unmatched_unique_names"]))
        print("selftest tamper (remove avm_alpha counterpart): gap detected (good)")
        print("SELFTEST PASS")
        return 0


def run_benchmark(iterations: int) -> int:
    times: List[float] = []
    last: Optional[dict] = None
    for _ in range(iterations):
        last = scan(DEFAULT_AVM, DEFAULT_SRC)
        times.append(last["elapsed_ms"])
    assert last is not None
    print("benchmark iterations=%d" % iterations)
    print("reference: files=%d functions=%d unique_names=%d"
          % (last["reference_files"], last["reference_functions"],
             last["reference_unique_names"]))
    print("project: files=%d functions=%d unique_names=%d"
          % (last["project_files"], last["project_functions"],
             last["project_unique_names"]))
    print("elapsed_ms: min=%.2f median=%.2f max=%.2f mean=%.2f"
          % (min(times), statistics.median(times), max(times), statistics.mean(times)))
    print("samples_ms=%s" % [round(x, 2) for x in times])
    return 0


def main(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    p_scan = sub.add_parser("scan")
    p_scan.add_argument("--avm", type=Path, default=DEFAULT_AVM)
    p_scan.add_argument("--src", type=Path, default=DEFAULT_SRC)
    p_scan.add_argument("--out", type=Path, default=DEFAULT_OUT)
    p_scan.add_argument("--no-write", action="store_true")
    p_bench = sub.add_parser("benchmark")
    p_bench.add_argument("--iterations", type=int, default=5)
    sub.add_parser("selftest")
    args = parser.parse_args(argv)

    if args.command == "selftest":
        return run_selftest()
    if args.command == "benchmark":
        return run_benchmark(args.iterations)
    if args.command == "scan":
        report = scan(args.avm, args.src)
        print_summary(report, None if args.no_write else args.out)
        return 0
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
