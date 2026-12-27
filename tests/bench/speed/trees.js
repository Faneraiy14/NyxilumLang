class Node { constructor(l, r) { this.l = l; this.r = r; } }
function make(d) { return d === 0 ? new Node(null, null) : new Node(make(d - 1), make(d - 1)); }
function count(t) { return t.l === null ? 1 : 1 + count(t.l) + count(t.r); }
let s = 0;
for (let i = 0; i < 40; i++) s += count(make(14));
console.log(s);
