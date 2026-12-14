#!/usr/bin/env python3
"""指定ディレクトリ配下の C ソース (*.c) を再帰的に探索して gcc でコンパイルする。

使い方の例:
  python3 build.py                                  # src 配下を build/ にコンパイル
  python3 build.py src --link -o app                # 全部コンパイルして 1 つの実行ファイル app にリンク
  python3 build.py src -I include -f "-Wall -Wextra -O2" -j 8
  python3 build.py src --exclude build tests        # 除外ディレクトリを指定
"""
import argparse
import os
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def find_c_files(root: Path, excludes: set[str]) -> list[Path]:
    """root 以下を再帰探索して .c ファイルを返す（excludes の名前のディレクトリは除外）。"""
    found = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = sorted(d for d in dirnames if d not in excludes)
        for name in sorted(filenames):
            if name.endswith(".c"):
                found.append(Path(dirpath) / name)
    return found


def compile_one(gcc: str, src: Path, root: Path, outdir: Path, flags: list[str]):
    """1 ファイルを .o にコンパイル。ディレクトリ階層は outdir 以下に再現する。"""
    obj = outdir / src.relative_to(root).with_suffix(".o")
    obj.parent.mkdir(parents=True, exist_ok=True)
    cmd = [gcc, "-c", str(src), "-o", str(obj), *flags]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    return src, obj, cmd, proc


def main() -> int:
    ap = argparse.ArgumentParser(description="ディレクトリ配下の C ファイルを一括コンパイル")
    ap.add_argument("root", nargs="?", type=Path, default=Path("src"),
                    help="探索するルートディレクトリ (既定: src)")
    ap.add_argument("-d", "--outdir", type=Path, default=Path("build"),
                    help="オブジェクトファイルの出力先 (既定: build)")
    ap.add_argument("-o", "--output", default="a.out",
                    help="--link 時の実行ファイル名 (既定: a.out)")
    ap.add_argument("--link", action="store_true", help="コンパイル後に全 .o をリンクする")
    ap.add_argument("-I", dest="includes", action="append", default=[],
                    help="インクルードディレクトリ (複数指定可)")
    ap.add_argument("-f", "--flags", default="-Wall -Wextra",
                    help='追加の gcc フラグ (例: "-Wall -O2 -std=c11")')
    ap.add_argument("-l", dest="libs", action="append", default=[],
                    help="リンクするライブラリ (例: -l m)")
    ap.add_argument("--exclude", nargs="*", default=[".git", "build"],
                    help="除外するディレクトリ名 (既定: .git build)")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 1,
                    help="並列数 (既定: CPU 数)")
    ap.add_argument("--gcc", default="gcc", help="使用するコンパイラ (既定: gcc)")
    args = ap.parse_args()

    root = args.root.resolve()
    if not root.is_dir():
        print(f"エラー: ディレクトリではありません: {root}", file=sys.stderr)
        return 2

    excludes = set(args.exclude) | {args.outdir.name}
    sources = find_c_files(root, excludes)
    if not sources:
        print(f"{root} 以下に .c ファイルが見つかりません")
        return 1

    include_dirs = list(args.includes)
    project_includes = Path(__file__).resolve().parent / "includes"
    if project_includes.is_dir() and str(project_includes) not in include_dirs:
        include_dirs.insert(0, str(project_includes))
    flags = shlex.split(args.flags) + [f"-I{i}" for i in include_dirs]
    outdir = args.outdir.resolve()
    print(f"{len(sources)} 個の .c ファイルを検出 (root={root})")

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        results = list(ex.map(lambda s: compile_one(args.gcc, s, root, outdir, flags), sources))

    failed, objects = 0, []
    for src, obj, cmd, proc in results:
        rel = src.relative_to(root)
        if proc.returncode == 0:
            print(f"[ OK ] {rel}")
            objects.append(obj)
        else:
            failed += 1
            print(f"[FAIL] {rel}")
        if proc.stderr.strip():
            print(proc.stderr.rstrip())

    print(f"結果: 成功 {len(objects)} / 失敗 {failed}")
    if failed:
        return 1

    if args.link:
        out = Path(args.output)
        cmd = [args.gcc, *map(str, objects), "-o", str(out)] + [f"-l{l}" for l in args.libs]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        if proc.returncode != 0:
            print("[FAIL] リンク失敗")
            print(proc.stderr.rstrip())
            return 1
        print(f"[ OK ] リンク完了 -> {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())