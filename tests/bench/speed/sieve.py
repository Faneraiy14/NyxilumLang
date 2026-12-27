def main():
    n = 5000000
    a = []
    for i in range(n + 1):
        a.append(True)
    i = 2
    while i * i <= n:
        if a[i]:
            j = i * i
            while j <= n:
                a[j] = False
                j += i
        i += 1
    c = 0
    for k in range(2, n + 1):
        if a[k]:
            c += 1
    print(c)

main()
