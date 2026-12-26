from math import sqrt, floor

class Body:
    __slots__ = ("x", "y", "vx", "vy", "m")

    def __init__(self, x, y, m):
        self.x, self.y, self.vx, self.vy, self.m = x, y, 0.0, 0.0, m

def main():
    b = [Body(i * 2, i * i, 1 + i) for i in range(5)]
    for step in range(200000):
        for i in range(5):
            p = b[i]
            for j in range(i + 1, 5):
                q = b[j]
                dx = p.x - q.x
                dy = p.y - q.y
                d = dx * dx + dy * dy + 0.01
                f = 0.001 / (d * sqrt(d))
                p.vx = p.vx - dx * q.m * f
                p.vy = p.vy - dy * q.m * f
                q.vx = q.vx + dx * p.m * f
                q.vy = q.vy + dy * p.m * f
        for p in b:
            p.x = p.x + 0.01 * p.vx
            p.y = p.y + 0.01 * p.vy
    print(floor(b[0].x * 1000000))

main()
