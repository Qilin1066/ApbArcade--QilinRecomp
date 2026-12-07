"""Cycle slices must advance time and fit the scheduler's signed count."""
import subprocess
import sys

failures = 0
for exe in sys.argv[1:]:
    for value in ["0", "-1", "1junk", "2147483648", "9223372036854775808"]:
        result = subprocess.run([exe, "missing-rom-for-cli-test", "--quantum", value], capture_output=True, timeout=10)
        if result.returncode != 2:
            print(f"FAIL {exe}: --quantum {value} returned {result.returncode}, expected 2")
            failures += 1
    result = subprocess.run([exe, "missing-rom-for-cli-test", "--quantum", "64"], capture_output=True, timeout=10)
    if result.returncode != 1:
        print(f"FAIL {exe}: valid quantum did not reach ROM validation")
        failures += 1
print(f"{failures} quantum-validation failures")
sys.exit(bool(failures))
