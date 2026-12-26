def main():
    n = 600
    total = 0
    for y in range(n):
        for x in range(n):
            cr = 2 * x / n - 1.5
            ci = 2 * y / n - 1
            zr = zi = 0.0
            k = 0
            while k < 200 and zr * zr + zi * zi < 4:
                t = zr * zr - zi * zi + cr
                zi = 2 * zr * zi + ci
                zr = t
                k += 1
            total += k
    print(total)

main()
