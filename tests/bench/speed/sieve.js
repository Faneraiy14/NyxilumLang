function main() {
  const n = 5000000, a = [];
  for (let i = 0; i <= n; i++) a.push(true);
  for (let i = 2; i * i <= n; i++) if (a[i]) for (let j = i * i; j <= n; j += i) a[j] = false;
  let c = 0;
  for (let k = 2; k <= n; k++) if (a[k]) c++;
  console.log(c);
}
main();
