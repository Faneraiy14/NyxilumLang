function main() {
  const n = 600; let total = 0;
  for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) {
    const cr = 2 * x / n - 1.5, ci = 2 * y / n - 1;
    let zr = 0, zi = 0, k = 0;
    while (k < 200 && zr * zr + zi * zi < 4) {
      const t = zr * zr - zi * zi + cr;
      zi = 2 * zr * zi + ci; zr = t; k++;
    }
    total += k;
  }
  console.log(total);
}
main();
