function main() {
  const base = ["кіт", "пес", "дім", "ліс", "ніч", "день", "сіль", "море"], parts = [];
  for (let i = 0; i < 300000; i++) parts.push(base[(i * 7 + Math.floor(i / 3)) % 8] + (i % 50));
  const text = parts.join(" "), m = new Map();
  for (const w of text.split(" ")) { if (m.has(w)) m.set(w, m.get(w) + 1); else m.set(w, 1); }
  let best = 0;
  for (const v of m.values()) if (v > best) best = v;
  console.log(m.size + " " + best);
}
main();
