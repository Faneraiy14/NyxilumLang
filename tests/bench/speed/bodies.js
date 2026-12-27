class Body { constructor(x, y, m) { this.x = x; this.y = y; this.vx = 0; this.vy = 0; this.m = m; } }
function main() {
  const b = [];
  for (let i = 0; i < 5; i++) b.push(new Body(i * 2, i * i, 1 + i));
  for (let step = 0; step < 200000; step++) {
    for (let i = 0; i < 5; i++) {
      const p = b[i];
      for (let j = i + 1; j < 5; j++) {
        const q = b[j], dx = p.x - q.x, dy = p.y - q.y;
        const d = dx * dx + dy * dy + 0.01, f = 0.001 / (d * Math.sqrt(d));
        p.vx = p.vx - dx * q.m * f; p.vy = p.vy - dy * q.m * f;
        q.vx = q.vx + dx * p.m * f; q.vy = q.vy + dy * p.m * f;
      }
    }
    for (const p of b) { p.x = p.x + 0.01 * p.vx; p.y = p.y + 0.01 * p.vy; }
  }
  console.log(Math.floor(b[0].x * 1000000));
}
main();
