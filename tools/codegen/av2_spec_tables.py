#!/usr/bin/env python3
"""AV2 specification Section 9 table code generator.

Reads the 245 per-table headers under spec/av2_v1.0.0/attachments/ (plus the
combined all_tables.h cross-check) and emits:
  - av2_spec_tables.h: C++17 constexpr arrays for every table.
  - av2_spec_tables_manifest.json: source inventory, shapes, hashes.

Commands:
  generate   generate header + manifest
  verify     re-parse sources and verify generated output is complete/exact
  selftest   prove verify rejects a tampered value and a missing table
  benchmark  time generate+verify over several iterations

The generated header is reference material only; per AGENTS.md it is not
ported encoder behavior and must not be hand-edited.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import statistics
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any, List

SCHEMA = "av2vk-spec-tables/1"
GENERATOR = "tools/codegen/av2_spec_tables.py"
HEADER_NAME = "av2_spec_tables.h"
MANIFEST_NAME = "av2_spec_tables_manifest.json"
REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_INPUT = REPO_ROOT / "spec" / "av2_v1.0.0" / "attachments"
DEFAULT_OUTPUT = REPO_ROOT / "generated"

COMMENT_RE = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
DECL_RE = re.compile(r"([A-Za-z_]\w*)\s*((?:\[\s*[^\]]*\]\s*)+)=\s*")
INT_RE = re.compile(r"^[+-]?(?:0[xX][0-9a-fA-F]+|\d+)$")
TOKEN_RE = re.compile(r"[{}]|[^,\s{}]+")
BRACKET_RE = re.compile(r"\[([^\]]*)\]")
BANNER_RE = re.compile(r"(?m)^/\*\s+([A-Za-z0-9_]+\.h)\s*\*/")
CLAIM_RE = re.compile(r"This file contains\s+(\d+)\s+table definitions")


class CodegenError(RuntimeError):
    pass


@dataclass
class Table:
    name: str
    file: str
    dims_raw: str
    shape: List[int]
    tokens: List[str]
    numeric: bool
    int_values: List[int]

    @property
    def leaves(self) -> int:
        return len(self.tokens)

    @property
    def leaf_sha256(self) -> str:
        payload = "\n".join(self.tokens).encode("ascii")
        return hashlib.sha256(payload).hexdigest()

    @property
    def cxx_name(self) -> str:
        return "k" + self.name


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def strip_comments(text: str) -> str:
    return COMMENT_RE.sub("", text)


def extract_body(text: str) -> str:
    first = text.find("{")
    if first < 0:
        raise CodegenError("no initializer brace found")
    depth = 0
    for i in range(first, len(text)):
        ch = text[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[first : i + 1]
    raise CodegenError("unterminated initializer brace")


def parse_nested(tokens: List[str]) -> Any:
    pos = 0

    def parse_list() -> List[Any]:
        nonlocal pos
        if tokens[pos] != "{":
            raise CodegenError("expected '{' at token %d" % pos)
        pos += 1
        items: List[Any] = []
        while pos < len(tokens):
            tok = tokens[pos]
            if tok == "}":
                pos += 1
                return items
            if tok == ",":
                pos += 1
                continue
            if tok == "{":
                items.append(parse_list())
            else:
                items.append(tok)
                pos += 1
        raise CodegenError("unterminated initializer list")

    root = parse_list()
    if pos != len(tokens):
        raise CodegenError("trailing tokens after initializer")
    return root


def shape_of(node: Any) -> List[int]:
    if not isinstance(node, list):
        return []
    if not node:
        return [0]
    shapes = {tuple(shape_of(child)) for child in node}
    if len(shapes) != 1:
        raise CodegenError("ragged initializer: child shapes differ")
    return [len(node)] + list(next(iter(shapes)))


def flatten(node: Any) -> List[str]:
    if isinstance(node, list):
        out: List[str] = []
        for child in node:
            out.extend(flatten(child))
        return out
    return [node]


def parse_table(path: Path) -> Table:
    raw = path.read_text(encoding="utf-8")
    text = strip_comments(raw)
    match = DECL_RE.search(text)
    if match is None:
        raise CodegenError("no table declaration found in %s" % path.name)
    name = match.group(1)
    dims_raw = " ".join(match.group(2).split())
    rest = text[match.end() :]
    if not rest.lstrip().startswith("{"):
        raise CodegenError("initializer does not start with '{' in %s" % path.name)
    body = extract_body(rest.lstrip())
    raw_tokens = TOKEN_RE.findall(body)
    # Some spec tables write negative literals with a space ("- 1"); join the
    # sign with the following numeric token.
    tokens: List[str] = []
    i = 0
    while i < len(raw_tokens):
        tok = raw_tokens[i]
        if (
            tok in ("-", "+")
            and i + 1 < len(raw_tokens)
            and INT_RE.match(raw_tokens[i + 1]) is not None
        ):
            tokens.append(tok + raw_tokens[i + 1])
            i += 2
        else:
            tokens.append(tok)
            i += 1
    nested = parse_nested(tokens)
    shape = shape_of(nested)
    leaves = flatten(nested)
    if not leaves:
        raise CodegenError("empty table in %s" % path.name)
    numeric = all(INT_RE.match(tok) is not None for tok in leaves)
    int_values: List[int] = []
    if numeric:
        int_values = [int(tok, 0) for tok in leaves]
    return Table(
        name=name,
        file=path.name,
        dims_raw=dims_raw,
        shape=shape,
        tokens=leaves,
        numeric=numeric,
        int_values=int_values,
    )


def load_tables(input_dir: Path) -> List[Table]:
    if not input_dir.is_dir():
        raise CodegenError("input directory not found: %s" % input_dir)
    files = sorted(
        p for p in input_dir.glob("*.h") if p.name != "all_tables.h"
    )
    if not files:
        raise CodegenError("no table headers found in %s" % input_dir)

    combined = input_dir / "all_tables.h"
    if not combined.is_file():
        raise CodegenError("missing combined header: %s" % combined)
    combined_text = combined.read_text(encoding="utf-8")
    banners = sorted(BANNER_RE.findall(combined_text))
    file_names = sorted(p.name for p in files)
    if banners != file_names:
        missing = sorted(set(file_names) - set(banners))
        extra = sorted(set(banners) - set(file_names))
        raise CodegenError(
            "all_tables.h inventory mismatch: files=%d banners=%d missing=%s extra=%s"
            % (len(file_names), len(banners), missing[:5], extra[:5])
        )
    claim = CLAIM_RE.search(combined_text)
    if claim is None or int(claim.group(1)) != len(files):
        raise CodegenError(
            "all_tables.h declared table count disagrees with %d table files"
            % len(files)
        )

    tables = [parse_table(p) for p in files]
    names = [t.name for t in tables]
    if len(set(names)) != len(names):
        dupes = sorted({n for n in names if names.count(n) > 1})
        raise CodegenError("duplicate table names: %s" % dupes[:5])
    return tables


def input_inventory(input_dir: Path) -> dict:
    files = sorted(
        p for p in input_dir.glob("*.h") if p.name != "all_tables.h"
    )
    entries = []
    tree_lines = []
    total_bytes = 0
    for p in files:
        data = p.read_bytes()
        total_bytes += len(data)
        h = sha256_bytes(data)
        entries.append({"file": p.name, "bytes": len(data), "sha256": h})
        tree_lines.append("%s:%s" % (p.name, h))
    combined = input_dir / "all_tables.h"
    combined_hash = sha256_file(combined) if combined.is_file() else None
    return {
        "file_count": len(entries),
        "total_bytes": total_bytes,
        "tree_sha256": sha256_bytes("\n".join(tree_lines).encode("ascii")),
        "combined_all_tables_sha256": combined_hash,
        "files": entries,
    }


def display_path(path: Path) -> str:
    try:
        return path.resolve().relative_to(REPO_ROOT).as_posix()
    except ValueError:
        return str(path).replace("\\", "/")


def emit_header(tables: List[Table], inventory: dict) -> str:
    numeric = sum(1 for t in tables if t.numeric)
    symbolic = len(tables) - numeric
    total_leaves = sum(t.leaves for t in tables)
    lines: List[str] = []
    lines.append("// Generated by %s. DO NOT EDIT." % GENERATOR)
    lines.append("// AV2 specification v1.0.0, Section 9 Additional Tables.")
    lines.append("// Source: %s (%d table headers; combined all_tables.h cross-checked)."
                 % ("spec/av2_v1.0.0/attachments", len(tables)))
    lines.append("// Tables: %d (numeric: %d, symbolic: %d); total leaves: %d."
                 % (len(tables), numeric, symbolic, total_leaves))
    lines.append("// Source tree sha256: %s" % inventory["tree_sha256"])
    lines.append("// all_tables.h sha256: %s" % inventory["combined_all_tables_sha256"])
    lines.append("// Reference software pin: AVM v1.0.0 commit "
                 "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.")
    lines.append("// Generated reference data only; not ported encoder behavior.")
    lines.append("#ifndef AV2VK_GENERATED_AV2_SPEC_TABLES_H_")
    lines.append("#define AV2VK_GENERATED_AV2_SPEC_TABLES_H_")
    lines.append("")
    lines.append("#include <cstdint>")
    lines.append("")
    lines.append("namespace av2vk {")
    lines.append("namespace generated {")
    lines.append("namespace spec_tables {")
    for t in tables:
        lines.append("")
        lines.append(
            "// source: %s; declared dims: %s; shape: %s; leaves: %d; kind: %s"
            % (t.file, t.dims_raw, t.shape, t.leaves,
               "numeric" if t.numeric else "symbolic")
        )
        if t.numeric:
            fits_i32 = all(-(2**31) <= v <= 2**31 - 1 for v in t.int_values)
            ctype = "int32_t" if fits_i32 else "int64_t"
            lines.append("inline constexpr %s %s[] = {" % (ctype, t.cxx_name))
            for i in range(0, len(t.int_values), 16):
                chunk = ", ".join(str(v) for v in t.int_values[i : i + 16])
                suffix = "," if i + 16 < len(t.int_values) else ""
                lines.append("    %s%s" % (chunk, suffix))
            lines.append("};")
        else:
            lines.append("inline constexpr const char *%s[] = {" % t.cxx_name)
            for i in range(0, len(t.tokens), 8):
                chunk = ", ".join('"%s"' % tok for tok in t.tokens[i : i + 8])
                suffix = "," if i + 8 < len(t.tokens) else ""
                lines.append("    %s%s" % (chunk, suffix))
            lines.append("};")
    lines.append("")
    lines.append("}  // namespace spec_tables")
    lines.append("}  // namespace generated")
    lines.append("}  // namespace av2vk")
    lines.append("")
    lines.append("#endif  // AV2VK_GENERATED_AV2_SPEC_TABLES_H_")
    lines.append("")
    return "\n".join(lines)


def build_manifest(tables: List[Table], inventory: dict, header_bytes: bytes) -> dict:
    return {
        "schema": SCHEMA,
        "generator": GENERATOR,
        "source_dir": "spec/av2_v1.0.0/attachments",
        "table_count": len(tables),
        "numeric_tables": sum(1 for t in tables if t.numeric),
        "symbolic_tables": sum(1 for t in tables if not t.numeric),
        "total_leaves": sum(t.leaves for t in tables),
        "input_inventory": inventory,
        "generated_header": HEADER_NAME,
        "generated_header_bytes": len(header_bytes),
        "generated_header_sha256": sha256_bytes(header_bytes),
        "tables": [
            {
                "name": t.name,
                "cxx_name": t.cxx_name,
                "file": t.file,
                "dims_raw": t.dims_raw,
                "shape": t.shape,
                "leaves": t.leaves,
                "kind": "numeric" if t.numeric else "symbolic",
                "leaf_sha256": t.leaf_sha256,
            }
            for t in tables
        ],
    }


def generate(input_dir: Path, output_dir: Path) -> dict:
    t0 = time.perf_counter()
    inventory = input_inventory(input_dir)
    tables = load_tables(input_dir)
    header = emit_header(tables, inventory).encode("utf-8")
    manifest = build_manifest(tables, inventory, header)
    manifest_bytes = (json.dumps(manifest, indent=2, sort_keys=False) + "\n").encode("utf-8")
    output_dir.mkdir(parents=True, exist_ok=True)
    (output_dir / HEADER_NAME).write_bytes(header)
    (output_dir / MANIFEST_NAME).write_bytes(manifest_bytes)
    elapsed_ms = (time.perf_counter() - t0) * 1000.0
    return {
        "tables": len(tables),
        "numeric": manifest["numeric_tables"],
        "symbolic": manifest["symbolic_tables"],
        "leaves": manifest["total_leaves"],
        "header_bytes": len(header),
        "header_sha256": manifest["generated_header_sha256"],
        "manifest_bytes": len(manifest_bytes),
        "elapsed_ms": elapsed_ms,
        "output_dir": str(output_dir),
    }


def verify(input_dir: Path, output_dir: Path) -> tuple[bool, List[str], dict]:
    t0 = time.perf_counter()
    problems: List[str] = []
    header_path = output_dir / HEADER_NAME
    manifest_path = output_dir / MANIFEST_NAME
    if not header_path.is_file():
        problems.append("missing generated header: %s" % header_path)
    if not manifest_path.is_file():
        problems.append("missing manifest: %s" % manifest_path)
    if problems:
        return False, problems, {"elapsed_ms": (time.perf_counter() - t0) * 1000.0}

    inventory = input_inventory(input_dir)
    tables = load_tables(input_dir)
    expected_header = emit_header(tables, inventory).encode("utf-8")
    expected_manifest = build_manifest(tables, inventory, expected_header)
    actual_header = header_path.read_bytes()
    try:
        actual_manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001 - report parse failure as a problem
        problems.append("manifest is not valid JSON: %s" % exc)
        return False, problems, {"elapsed_ms": (time.perf_counter() - t0) * 1000.0}

    if actual_manifest.get("schema") != SCHEMA:
        problems.append("manifest schema mismatch: %r" % actual_manifest.get("schema"))
    if actual_manifest.get("table_count") != len(tables):
        problems.append(
            "manifest table_count %r != source table count %d"
            % (actual_manifest.get("table_count"), len(tables))
        )
    if actual_manifest.get("input_inventory") != inventory:
        problems.append("manifest input inventory does not match current spec files")
    if actual_manifest.get("tables") != expected_manifest["tables"]:
        problems.append("manifest table metadata differs from freshly parsed sources")
    if actual_manifest.get("generated_header_sha256") != sha256_bytes(actual_header):
        problems.append("manifest header sha256 does not match generated header bytes")
    if actual_header != expected_header:
        problems.append(
            "generated header differs from freshly generated source (actual %s, expected %s)"
            % (sha256_bytes(actual_header), sha256_bytes(expected_header))
        )
    # Completeness check on the generated header text itself.
    actual_text = actual_header.decode("utf-8", errors="replace")
    for t in tables:
        marker = "inline constexpr "
        idx = actual_text.find(marker + "int32_t %s[]" % t.cxx_name)
        if idx < 0 and t.numeric:
            idx = actual_text.find(marker + "int64_t %s[]" % t.cxx_name)
        if idx < 0 and not t.numeric:
            idx = actual_text.find(marker + "const char *%s[]" % t.cxx_name)
        if idx < 0:
            problems.append("generated header is missing table %s (%s)" % (t.name, t.file))
    emitted = set(re.findall(
        r"(?m)^inline constexpr (?:int32_t|int64_t|const char \*)(k[A-Za-z0-9_]+)\[\] = \{",
        actual_text))
    expected_names = {t.cxx_name for t in tables}
    extra = sorted(emitted - expected_names)
    if extra:
        problems.append("generated header has unexpected tables: %s" % extra[:5])

    elapsed_ms = (time.perf_counter() - t0) * 1000.0
    info = {
        "tables": len(tables),
        "numeric": sum(1 for t in tables if t.numeric),
        "symbolic": sum(1 for t in tables if not t.numeric),
        "leaves": sum(t.leaves for t in tables),
        "header_bytes": len(actual_header),
        "header_sha256": sha256_bytes(actual_header),
        "elapsed_ms": elapsed_ms,
    }
    return (len(problems) == 0), problems, info


def run_selftest() -> int:
    ok = True
    with tempfile.TemporaryDirectory(prefix="av2vk_codegen_selftest_") as td:
        out = Path(td)
        result = generate(DEFAULT_INPUT, out)
        passed, problems, info = verify(DEFAULT_INPUT, out)
        print("selftest pristine: %s (tables=%d leaves=%d elapsed_ms=%.2f)"
              % ("PASS" if passed else "FAIL", info.get("tables", -1),
                 info.get("leaves", -1), info.get("elapsed_ms", -1.0)))
        if not passed:
            for p in problems:
                print("  pristine problem: %s" % p)
            return 1
        header_path = out / HEADER_NAME
        manifest_path = out / MANIFEST_NAME
        original_header = header_path.read_bytes()
        original_manifest = manifest_path.read_bytes()

        # 1. Tamper one numeric literal in the generated header.
        text = original_header.decode("utf-8")
        m = re.search(r"(inline constexpr int(?:32|64)_t k\w+\[\] = \{\n    )(\d+)", text)
        if m is None:
            print("selftest FAIL: could not find a numeric literal to tamper")
            return 1
        old_val = m.group(2)
        new_val = str(int(old_val) + 1)
        tampered = text[: m.start(2)] + new_val + text[m.end(2) :]
        header_path.write_bytes(tampered.encode("utf-8"))
        passed_t, problems_t, _ = verify(DEFAULT_INPUT, out)
        print("selftest tampered value (%s -> %s): %s"
              % (old_val, new_val, "REJECTED (good)" if not passed_t else "ACCEPTED (BAD)"))
        if passed_t:
            ok = False
        else:
            for p in problems_t:
                print("  detected: %s" % p)
        header_path.write_bytes(original_header)

        # 2. Drop the last table from the manifest: must be detected.
        manifest = json.loads(original_manifest.decode("utf-8"))
        dropped = manifest["tables"].pop()
        manifest["table_count"] = len(manifest["tables"])
        manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        passed_m, problems_m, _ = verify(DEFAULT_INPUT, out)
        print("selftest missing table (%s): %s"
              % (dropped["name"], "REJECTED (good)" if not passed_m else "ACCEPTED (BAD)"))
        if passed_m:
            ok = False
        else:
            for p in problems_m:
                print("  detected: %s" % p)
        manifest_path.write_bytes(original_manifest)

        # 3. Restored output must verify again.
        passed_r, problems_r, _ = verify(DEFAULT_INPUT, out)
        print("selftest restored: %s" % ("PASS" if passed_r else "FAIL"))
        if not passed_r:
            ok = False
            for p in problems_r:
                print("  restored problem: %s" % p)
    print("SELFTEST %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def run_benchmark(iterations: int) -> int:
    gen_ms: List[float] = []
    ver_ms: List[float] = []
    with tempfile.TemporaryDirectory(prefix="av2vk_codegen_bench_") as td:
        out = Path(td)
        for _ in range(iterations):
            r = generate(DEFAULT_INPUT, out)
            gen_ms.append(r["elapsed_ms"])
            ok, problems, info = verify(DEFAULT_INPUT, out)
            if not ok:
                print("benchmark verify FAILED: %s" % problems[:3])
                return 1
            ver_ms.append(info["elapsed_ms"])

    def stats(values: List[float]) -> dict:
        return {
            "min_ms": min(values),
            "median_ms": statistics.median(values),
            "max_ms": max(values),
            "mean_ms": statistics.mean(values),
        }

    print("benchmark iterations=%d" % iterations)
    print("generate: %s" % json.dumps(stats(gen_ms)))
    print("verify:   %s" % json.dumps(stats(ver_ms)))
    print("generate_samples_ms=%s" % [round(x, 2) for x in gen_ms])
    print("verify_samples_ms=%s" % [round(x, 2) for x in ver_ms])
    return 0


def main(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("generate", "verify"):
        p = sub.add_parser(name)
        p.add_argument("--input", type=Path, default=DEFAULT_INPUT)
        p.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT)
    p_bench = sub.add_parser("benchmark")
    p_bench.add_argument("--iterations", type=int, default=5)
    sub.add_parser("selftest")
    args = parser.parse_args(argv)

    try:
        if args.command == "selftest":
            return run_selftest()
        if args.command == "benchmark":
            return run_benchmark(args.iterations)
        if args.command == "generate":
            r = generate(args.input, args.output_dir)
            print("codegen generate: tables=%d numeric=%d symbolic=%d leaves=%d header_bytes=%d manifest_bytes=%d elapsed_ms=%.2f"
                  % (r["tables"], r["numeric"], r["symbolic"], r["leaves"],
                     r["header_bytes"], r["manifest_bytes"], r["elapsed_ms"]))
            print("header: %s" % (args.output_dir / HEADER_NAME))
            print("header_sha256: %s" % r["header_sha256"])
            print("manifest: %s" % (args.output_dir / MANIFEST_NAME))
            return 0
        if args.command == "verify":
            ok, problems, info = verify(args.input, args.output_dir)
            print("codegen verify: tables=%d numeric=%d symbolic=%d leaves=%d header_bytes=%d elapsed_ms=%.2f"
                  % (info.get("tables", -1), info.get("numeric", -1),
                     info.get("symbolic", -1), info.get("leaves", -1),
                     info.get("header_bytes", -1), info.get("elapsed_ms", -1.0)))
            if ok:
                print("RESULT PASS: generated tables are complete and match the pinned spec files.")
                return 0
            print("RESULT FAIL: %d problem(s)" % len(problems))
            for p in problems:
                print("  - %s" % p)
            return 1
    except CodegenError as exc:
        print("codegen ERROR: %s" % exc)
        return 2
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
