def main():
    base = ["кіт", "пес", "дім", "ліс", "ніч", "день", "сіль", "море"]
    parts = []
    for i in range(300000):
        parts.append(base[(i * 7 + i // 3) % 8] + str(i % 50))
    text = " ".join(parts)
    m = {}
    for w in text.split(" "):
        if w in m:
            m[w] = m[w] + 1
        else:
            m[w] = 1
    best = 0
    for k in m:
        if m[k] > best:
            best = m[k]
    print(len(m), best)

main()
