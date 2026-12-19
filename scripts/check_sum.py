"""check_sum.py <a.csv> <b.csv> <sum.csv>: sum == a + b in every row with the same time"""
import sys

a, b, total = (dict(line.strip().split(",") for line in open(path)) for path in sys.argv[1:])
common = a.keys() & b.keys() & total.keys()
wrong = [t for t in common if abs(float(a[t]) + float(b[t]) - float(total[t])) > 1e-9]
different = sum(a[t] != b[t] for t in common)
print("fine" if len(common) > 500 and different > 100 and not wrong else f"{len(common)} common rows, {different} with a != b, {len(wrong)} wrong")
