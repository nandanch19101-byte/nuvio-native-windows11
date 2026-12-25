#!/usr/bin/env python3
"""Parallel Windows UCRT64 build & staging script (no MSYS POSIX runtime required)."""
import glob
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
UCRT_BIN = r"C:\msys64\ucrt64\bin"
UCRT_INC = r"C:\msys64\ucrt64\include"
UCRT_LIB = r"C:\msys64\ucrt64\lib"
GCC = os.path.join(UCRT_BIN, "gcc.exe")
VERSION = "2.0.8"


def load_client_secret_defines() -> list[str]:
    mapping = {
        "NUVIO_SUPABASE_URL": "NV_SUPABASE_URL",
        "NUVIO_SUPABASE_ANON_KEY": "NV_SUPABASE_ANON_KEY",
        "TV_LOGIN_WEB_BASE_URL": "NV_TV_LOGIN_BASE",
        "TRAKT_CLIENT_ID": "NV_TRAKT_CLIENT_ID",
        "TRAKT_CLIENT_SECRET": "NV_TRAKT_CLIENT_SECRET",
        "SIMKL_CLIENT_ID": "NV_SIMKL_CLIENT_ID",
        "SIMKL_APP_NAME": "NV_SIMKL_APP",
        "TMDB_API_KEY": "NV_TMDB_API_KEY",
    }
    vals: dict[str, str] = {}
    lp = os.path.join(REPO_ROOT, "local.properties")
    if os.path.exists(lp):
        with open(lp, "r", encoding="utf-8", errors="ignore") as f:
            for line in f:
                line = line.strip()
                if not line or line.startswith("#") or "=" not in line:
                    continue
                k, v = line.split("=", 1)
                vals[k.strip()] = v.strip()
    cs = os.path.join(REPO_ROOT, "win32", "client_secrets.json")
    if os.path.exists(cs):
        with open(cs, "r", encoding="utf-8", errors="ignore") as f:
            data = json.load(f)
            if isinstance(data, dict):
                for k, v in data.items():
                    if isinstance(v, str) and v.strip():
                        vals[k.strip()] = v.strip()
    defs = []
    for src_k, macro in mapping.items():
        v = vals.get(src_k, "")
        if v:
            esc = v.replace("\\", "\\\\").replace('"', '\\"')
            defs.append(f'-D{macro}="{esc}"')
    return defs

OBJ_DIR = os.path.join(REPO_ROOT, "build", "win", "obj")
OUT_DIR = os.path.join(REPO_ROOT, "build", "win")
BIN = os.path.join(OUT_DIR, "nuvio-native.exe")

CFLAGS = [
    "-O2",
    "-g",
    "-std=gnu11",
    "-include", "win32/win_compat.h",
    "-Iwin32/compat_inc",
    "-Isrc",
    f"-I{UCRT_INC}",
    f"-I{UCRT_INC}/SDL2",
    "-DNV_LINUX_DESKTOP",
    "-DNV_WINDOWS",
    "-DNV_P2P_MOTOR",
    "-DNV_P2P_SBENGINE",
    f'-DNV_VERSAO="{VERSION}"',
    "-Wno-deprecated-declarations",
] + load_client_secret_defines()

LDFLAGS = [
    "-mwindows",
    f"-L{UCRT_LIB}",
    "-lmingw32",
    "-lSDL2main",
    "-lSDL2",
    "-lSDL2_image",
    "-lSDL2_ttf",
    "-lGLESv2",
    "-lEGL",
    "-lmpv",
    "-lz",
    "-lws2_32",
    "-lshell32",
    "-ladvapi32",
    "-lcomdlg32",
    "-lpsapi",
    "-lwinmm",
    "-lm",
    "-lpthread",
]


def needs_rebuild(src: str, obj: str, dep: str) -> bool:
    if not os.path.exists(obj):
        return True
    obj_mtime = os.path.getmtime(obj)
    if os.path.getmtime(src) > obj_mtime:
        return True
    if os.path.exists(dep):
        try:
            with open(dep, "r", encoding="utf-8", errors="ignore") as f:
                text = f.read().replace("\\\n", " ")
            parts = text.split(":", 1)
            if len(parts) == 2:
                for tok in parts[1].split():
                    p = tok.strip()
                    if p and os.path.exists(p) and os.path.getmtime(p) > obj_mtime:
                        return True
        except OSError:
            return True
    return False


def compile_one(src_rel: str) -> tuple[str, int, str]:
    obj = os.path.join(OBJ_DIR, src_rel[:-2] + ".o")
    dep = obj[:-2] + ".d"
    os.makedirs(os.path.dirname(obj), exist_ok=True)
    if not needs_rebuild(src_rel, obj, dep):
        return src_rel, 0, ""
    cmd = [GCC, *CFLAGS, "-MD", "-MP", "-MF", dep, "-c", src_rel, "-o", obj]
    res = subprocess.run(cmd, cwd=REPO_ROOT, capture_output=True, text=True)
    return src_rel, res.returncode, (res.stderr + res.stdout) or f"exit code {res.returncode}"


def collect_dlls(seeds: list[str]) -> list[str]:
    objdump = os.path.join(UCRT_BIN, "objdump.exe")
    copied: dict[str, str] = {}
    queue = list(seeds)
    visited = set()
    while queue:
        cur = queue.pop(0)
        if not os.path.exists(cur) or cur.lower() in visited:
            continue
        visited.add(cur.lower())
        res = subprocess.run([objdump, "-p", cur], capture_output=True, text=True)
        for line in res.stdout.splitlines():
            if "DLL Name:" not in line:
                continue
            dll_name = line.split("DLL Name:", 1)[1].strip()
            src_dll = os.path.join(UCRT_BIN, dll_name)
            if os.path.exists(src_dll) and dll_name.lower() not in copied:
                copied[dll_name.lower()] = src_dll
                queue.append(src_dll)
    return sorted(copied.values())


def main() -> int:
    os.environ["PATH"] = UCRT_BIN + os.pathsep + os.environ.get("PATH", "")
    os.chdir(REPO_ROOT)
    srcs = sorted(glob.glob("src/*.c") + glob.glob("src/dts/*.c")) + ["win32/win_sys.c"]
    srcs = [s.replace("\\", "/") for s in srcs]
    if "src/qjs.c" in srcs:
        srcs.remove("src/qjs.c")
        srcs.insert(0, "src/qjs.c")

    jobs = max(2, os.cpu_count() or 4)
    print(f"[win32] Compiling {len(srcs)} translation units with {jobs} workers...")
    errors = []
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futs = [pool.submit(compile_one, s) for s in srcs]
        for fut in as_completed(futs):
            src_rel, rc, out = fut.result()
            if rc != 0:
                errors.append((src_rel, out))
            elif out.strip():
                # Print concise warnings only if needed
                pass

    if errors:
        print(f"[win32] Compilation failed in {len(errors)} file(s):", file=sys.stderr)
        for src_rel, out in sorted(errors)[:15]:
            print(f"--- {src_rel} ---\n{out}", file=sys.stderr)
        return 1

    objs = [os.path.join("build", "win", "obj", s[:-2] + ".o").replace("\\", "/") for s in srcs]
    rc_path = os.path.join(REPO_ROOT, "win32", "app.rc")
    rc_obj = os.path.join("build", "win", "obj", "win32", "app_res.o").replace("\\", "/")
    if os.path.exists(rc_path):
        windres = os.path.join(UCRT_BIN, "windres.exe")
        if os.path.exists(windres):
            os.makedirs(os.path.dirname(rc_obj), exist_ok=True)
            wr = subprocess.run([windres, rc_path, "-O", "coff", "-o", rc_obj], cwd=REPO_ROOT, capture_output=True, text=True)
            if wr.returncode == 0:
                objs.append(rc_obj)
    os.makedirs(OUT_DIR, exist_ok=True)
    rsp_path = os.path.join(OUT_DIR, "objs.rsp")
    with open(rsp_path, "w", encoding="utf-8") as rsp:
        rsp.write("\n".join(objs) + "\n")
    if not os.path.exists(BIN) or any(os.path.getmtime(o) > os.path.getmtime(BIN) for o in objs):
        print(f"[win32] Linking {BIN}...", flush=True)
        link_res = subprocess.run([GCC, f"@{rsp_path}", "-o", BIN, *LDFLAGS], cwd=REPO_ROOT, capture_output=True, text=True)
        if link_res.returncode != 0:
            print("[win32] Link failed:\n" + link_res.stdout + link_res.stderr, file=sys.stderr)
            return link_res.returncode
    else:
        print(f"[win32] Up to date: {BIN}", flush=True)

    seeds = [
        BIN,
        os.path.join(UCRT_BIN, "libcurl-4.dll"),
        os.path.join(UCRT_BIN, "libEGL.dll"),
        os.path.join(UCRT_BIN, "libGLESv2.dll"),
        os.path.join(UCRT_BIN, "libmpv-2.dll"),
        os.path.join(UCRT_BIN, "SDL2.dll"),
        os.path.join(UCRT_BIN, "SDL3.dll"),
        os.path.join(UCRT_BIN, "SDL2_image.dll"),
        os.path.join(UCRT_BIN, "SDL2_ttf.dll"),
        os.path.join(UCRT_BIN, "libjpeg-8.dll"),
        os.path.join(UCRT_BIN, "libpng16-16.dll"),
        os.path.join(UCRT_BIN, "libwebp-7.dll"),
        os.path.join(UCRT_BIN, "libwebpdecoder-3.dll"),
        os.path.join(UCRT_BIN, "libwebpdemux-2.dll"),
        os.path.join(REPO_ROOT, "win32", "libsbengine.dll"),
    ]
    for s in seeds[1:]:
        if os.path.exists(s):
            shutil.copy2(s, os.path.join(OUT_DIR, os.path.basename(s)))
    dlls = collect_dlls(seeds)
    for d in dlls:
        shutil.copy2(d, os.path.join(OUT_DIR, os.path.basename(d)))

    ca_src = r"C:\msys64\ucrt64\etc\ssl\certs\ca-bundle.crt"
    if os.path.exists(ca_src):
        shutil.copy2(ca_src, os.path.join(OUT_DIR, "curl-ca-bundle.crt"))

    bat_src = os.path.join(REPO_ROOT, "win32", "add-addons.bat")
    if os.path.exists(bat_src):
        shutil.copy2(bat_src, os.path.join(OUT_DIR, "add-addons.bat"))

    is_junction = getattr(os.path, "isjunction", lambda _p: False)
    for asset in ("art", "fonts"):
        src_asset = os.path.join(REPO_ROOT, "deploy", "app", asset)
        dst_asset = os.path.join(OUT_DIR, asset)
        if not os.path.exists(src_asset):
            continue
        if not os.path.exists(dst_asset):
            mk = subprocess.run(["cmd", "/c", "mklink", "/J", dst_asset, src_asset], capture_output=True)
            if mk.returncode != 0:
                shutil.copytree(src_asset, dst_asset)
        elif not is_junction(dst_asset) and not os.path.islink(dst_asset):
            for dirpath, _dirnames, filenames in os.walk(src_asset):
                rel = os.path.relpath(dirpath, src_asset)
                dst_sub = dst_asset if rel == "." else os.path.join(dst_asset, rel)
                os.makedirs(dst_sub, exist_ok=True)
                for fn in filenames:
                    s_file = os.path.join(dirpath, fn)
                    d_file = os.path.join(dst_sub, fn)
                    if not os.path.exists(d_file) or os.path.getmtime(s_file) > os.path.getmtime(d_file) + 1e-6:
                        shutil.copy2(s_file, d_file)

    print(f"[win32] Build succeeded: {BIN} (staged {len(dlls) + 6} DLLs)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
