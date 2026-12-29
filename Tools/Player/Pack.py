"""Package two clean Windows release builds from the same Git revision. No publishing."""
import argparse
import hashlib
import os
import subprocess
import tempfile
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
FRAMEWORK = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319"
SERVER = {"SkyrimTogetherServer.exe", "STServer.dll"}
NATIVE = {"SkyrimTogether.exe", "TPProcess.exe", "EarlyLoad.dll"}
LIBS = ("TiltedConnect", "TiltedHooks", "TiltedUI", "TiltedReverse")


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def git(*args):
    return subprocess.check_output(["git", "-C", ROOT, *args], text=True).strip()


def compile_panel(dest):
    refs = [FRAMEWORK / "WPF" / (name + ".dll")
            for name in ("PresentationCore", "PresentationFramework", "WindowsBase")]
    subprocess.run([FRAMEWORK / "csc.exe", "/nologo", "/target:winexe", "/platform:x64",
                    "/codepage:65001", "/langversion:5", "/optimize+", "/warnaserror",
                    "/resource:Window.xaml,Window.xaml", "/win32manifest:Gardner.manifest",
                    "/win32icon:Gardner.ico", "/out:" + str(dest), "/r:System.Xaml.dll",
                    "/r:System.Windows.Forms.dll", *("/r:" + str(ref) for ref in refs),
                    "Gardner.cs", "Setup.cs", "Session.cs"], cwd=HERE, check=True)


def tree(path):
    require(path.is_dir(), "Directory missing: " + str(path))
    return {p.relative_to(path).as_posix(): p for p in path.rglob("*") if p.is_file()}


def native(path, runtime, commit):
    data = {}
    for name, file in tree(path).items():
        if file.suffix.lower() == ".pdb" or name.endswith("Tests.exe") or name == "GardnerPeer.exe":
            continue
        require(file.suffix.lower() not in {".ini", ".dmp", ".ess", ".log", ".skse", ".bsa", ".esm", ".binlog"},
                "Use a fresh staging directory. Found " + name)
        if file.suffix.lower() == ".exe":
            require(name in NATIVE | SERVER, "Unexpected executable: " + name)
        if name in SERVER or name == "SkyrimTogether.exe":
            image = file.read_bytes()
            require(("gardner-lab-" + commit).encode() in image, "Build ID mismatch: " + str(file))
            if name == "SkyrimTogether.exe":
                require(runtime.encode() in image and b"GARDNER_PLAYER_HOME" in image,
                        "Wrong runtime or launcher: " + str(file))
        data[name] = file
    require((NATIVE | SERVER | {"libcef.dll", "icudtl.dat", "assets/images/cursor.png"}) <= data.keys(),
            "Incomplete xmake install output")
    return data


def digest(file):
    with file.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--steam1170", type=Path, required=True, help="Staged bin for 1.6.1170")
    p.add_argument("--steam1704", type=Path, required=True, help="Staged bin for 1.7.104")
    p.add_argument("--ui", type=Path, default=ROOT / "Code/skyrim_ui/dist/UI")
    p.add_argument("--notices", type=Path, required=True, help="Reviewed third-party notices")
    p.add_argument("--out", type=Path, required=True, help="New ZIP outside the checkout")
    args = p.parse_args()
    out = args.out.resolve()
    require(not out.is_relative_to(ROOT) and not out.exists() and out.suffix.lower() == ".zip",
            "Choose a new ZIP outside the project.")
    require(not git("status", "--porcelain"), "Commit the source before building.")
    rev = git("rev-parse", "HEAD")
    first = native(args.steam1170, "1.6.1170.0", rev)
    second = native(args.steam1704, "1.7.104.0", rev)
    require(first.keys() == second.keys(), "Runtime layouts differ.")
    items = {}
    for name, file in first.items():
        if name in NATIVE:
            items["Files/1170/Client/" + name] = file
            items["Files/1704/Client/" + name] = second[name]
        else:
            if name not in SERVER:
                require(digest(file) == digest(second[name]), "Shared component mismatch: " + name)
            items[("Files/Server/" if name in SERVER else "Files/Client/") + name] = file
    ui = tree(args.ui)
    require({"main.js", "index.html", "3rdpartylicenses.txt"} <= ui.keys(), "Missing UI build.")
    items.update({"Files/Client/UI/" + key: value for key, value in ui.items()})
    for name in git("ls-files", "--", "GameFiles/Skyrim").splitlines():
        require(Path(name).suffix.lower() in {".esp",".nif",".psc",".pex",".txt"}, "Check game asset " + name)
        items["Files/Data/" + name.removeprefix("GameFiles/Skyrim/")] = ROOT / name
    items["START HERE.txt"] = HERE / "START HERE.txt"
    items["Licenses/LICENSE"] = ROOT / "LICENSE"
    items["Licenses/PROVENANCE.md"] = ROOT / "PROVENANCE.md"
    for lib in LIBS:
        items["Licenses/Libraries/" + lib + "/LICENSE"] = ROOT / "Libraries" / lib / "LICENSE"
    notices = tree(args.notices)
    require(notices, "No notices supplied.")
    for name, file in notices.items():
        require(file.suffix.lower() in {".md", ".txt", ".html", ".rst"}, "Check notice " + name)
        items["Licenses/Dependencies/" + name] = file
    with tempfile.TemporaryDirectory(prefix="gardner-package-") as temp:
        tmp = Path(temp)
        compile_panel(tmp / "Gardner.exe")
        items["Gardner.exe"] = tmp / "Gardner.exe"
        source = tmp / "Gardner.bundle"
        branch = git("branch", "--show-current")
        require(branch, "Check out a local branch before packaging.")
        git("bundle", "create", str(source), "HEAD", "refs/heads/" + branch)
        items["Source/Gardner.bundle"] = source
        require(git("rev-parse", "HEAD") == rev and not git("status", "--porcelain"), "Source changed.")
        with zipfile.ZipFile(out, "x", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            z.writestr("Files/build.txt", rev + "\n")
            for name, path in sorted(items.items()):
                z.write(path, name)
        with zipfile.ZipFile(out) as z:
            require(z.testzip() is None, "ZIP verification failed.")
        out.with_suffix(".sha256").write_text(digest(out) + "  " + out.name + "\n", encoding="ascii")
        print(f"Verified {out.name} ({len(items) + 1} files) from {rev}")


if __name__ == "__main__":
    main()
