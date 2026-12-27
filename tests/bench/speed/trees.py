class Node:
    __slots__ = ("l", "r")

    def __init__(self, l, r):
        self.l, self.r = l, r

def make(d):
    return Node(None, None) if d == 0 else Node(make(d - 1), make(d - 1))

def count(t):
    return 1 if t.l is None else 1 + count(t.l) + count(t.r)

print(sum(count(make(14)) for i in range(40)))
