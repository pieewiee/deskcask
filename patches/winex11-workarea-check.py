#!/usr/bin/env python3
"""Exercise the calculations in winex11-workarea-multimonitor.patch."""
def work(mon, mons, area):
    g = [None] * 4                                   # left, top, right, bottom. The smallest gap gives the panel size.
    for l, t, r, b in mons:
        for i, (hit, d) in enumerate([(l <= area[0], area[0] - l), (t <= area[1], area[1] - t),
                                      (r >= area[2], r - area[2]), (b >= area[3], b - area[3])]):
            if hit and (g[i] is None or d < g[i]): g[i] = d
    l, t, r, b = mon
    return (l + (g[0] or 0), t + (g[1] or 0), r - (g[2] or 0), b - (g[3] or 0))

dp, edp, area = (1920, 0, 5360, 1440), (0, 129, 1920, 1329), (0, 0, 5360, 1281)   # 48 px bottom panel on each monitor
assert work(dp, [dp, edp], area) == (1920, 0, 5360, 1392)
assert work(edp, [dp, edp], area) == (0, 129, 1920, 1281)
one = (0, 0, 3440, 1440)
assert work(one, [one], (0, 0, 3440, 1392)) == (0, 0, 3440, 1392)
print("ok")
