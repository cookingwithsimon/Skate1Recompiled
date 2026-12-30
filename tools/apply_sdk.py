"""Apply the integration patch to the pinned SDK without replacing local edits."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / "third_party/rexglue-sdk"
PATCH = ROOT / "patches/rexglue-0.10-skate1.patch"
GAMMA = ROOT / "patches/rexglue-native-gamma.patch"
INPUT = ROOT / "patches/rexglue-stick-input.patch"


def main():
    if not (SDK / ".git").exists():
        raise SystemExit("Initialize third_party/rexglue-sdk first")
    git = ["git", "-C", str(SDK)]
    pending = [str(p) for p in (PATCH, GAMMA, INPUT)
               if subprocess.run([*git, "apply", "--reverse", "--check", str(p)],
                                 stderr=subprocess.DEVNULL).returncode != 0]
    if not pending:
        print("Skate 1 SDK patch is already applied.")
        return
    expected = subprocess.check_output(
        ["git", "-C", str(ROOT), "rev-parse", "HEAD:third_party/rexglue-sdk"],
        text=True).strip()
    if subprocess.check_output([*git, "rev-parse", "HEAD"], text=True).strip() != expected:
        raise SystemExit(f"SDK checkout differs from the project pin {expected}. No patch applied.")
    # A normal git apply is atomic and refuses conflicting local modifications.
    subprocess.run([*git, "apply", "--whitespace=error", *pending], check=True)
    print("Applied the Skate 1 SDK patch.")


if __name__ == "__main__":
    main()
