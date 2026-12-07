"""Invalid lifter-check arguments fail before touching fixture files."""
import subprocess
import sys

invalid = [[], ["--trials"], ["--unknown", "1"], ["--trials", "0"], ["--trials", "-1"],
           ["--trials", "1junk"], ["--trials", "2147483648"], ["--trials", "text"],
           ["--trials", "1", "extra"]]
failures = 0
for exe in sys.argv[1:]:
    for args in invalid:
        command = [exe] if not args else [exe, "missing-fixture-for-cli-test", *args]
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10)
        if result.returncode != 2:
            print(f"FAIL {exe}: {args} returned {result.returncode}, expected 2")
            failures += 1
    result = subprocess.run([exe, "missing-fixture-for-cli-test", "--trials", "1"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10)
    if result.returncode != 1:
        print(f"FAIL {exe}: valid options did not reach fixture validation")
        failures += 1
print(f"{failures} argument-validation failures")
sys.exit(bool(failures))
