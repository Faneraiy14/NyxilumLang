// gen.mjs - випадки для webcrypto_test.sh зі справжнього WebCrypto (Node, globalThis.crypto.subtle - та сама
// модель, що в браузері Обрію): ключі pkcs8/spki/jwk/raw, ECDH, ECDSA (випадковий k), AES-GCM, HKDF, PBKDF2.
//   node gen.mjs N SEED > cases.json      потім: node gen.mjs --check cases.json out.json
import { readFileSync } from "node:fs";
const S = globalThis.crypto.subtle;
const hex = (b) => Buffer.from(new Uint8Array(b)).toString("hex");
const unhex = (h) => new Uint8Array(Buffer.from(h, "hex"));
let seed = 1;
const rnd = () => { seed = (seed * 1103515245 + 12345) % 2147483648; return seed / 2147483648; };
const rb = (n) => { const a = new Uint8Array(n); for (let i = 0; i < n; i++) a[i] = Math.floor(rnd() * 256); return a; };
const HASH = { "P-256": "SHA-256", "P-384": "SHA-384" };

async function gen(N) {
  const out = [];
  for (let i = 0; i < N; i++) {
    const curve = i % 3 === 2 ? "P-384" : "P-256";
    const ka = await S.generateKey({ name: "ECDH", namedCurve: curve }, true, ["deriveBits"]);
    const kb = await S.generateKey({ name: "ECDH", namedCurve: curve }, true, ["deriveBits"]);
    const bits = curve === "P-256" ? 256 : 384;
    const shared = await S.deriveBits({ name: "ECDH", public: kb.publicKey }, ka.privateKey, bits);
    const ks = await S.generateKey({ name: "ECDSA", namedCurve: curve }, true, ["sign", "verify"]);
    const msg = rb(Math.floor(rnd() * 300));
    const sig = await S.sign({ name: "ECDSA", hash: HASH[curve] }, ks.privateKey, msg);
    const key = rb(rnd() < 0.5 ? 16 : 32), iv = rb(12), aad = rb(Math.floor(rnd() * 20)), pt = rb(Math.floor(rnd() * 500));
    const ak = await S.importKey("raw", key, "AES-GCM", false, ["encrypt"]);
    const ct = await S.encrypt({ name: "AES-GCM", iv, additionalData: aad }, ak, pt);
    const ikm = rb(32), salt = rb(16), info = rb(10);
    const hk = await S.importKey("raw", ikm, "HKDF", false, ["deriveBits"]);
    const hkdf = await S.deriveBits({ name: "HKDF", hash: "SHA-256", salt, info }, hk, 512);
    const pw = rb(12);
    const pk = await S.importKey("raw", pw, "PBKDF2", false, ["deriveBits"]);
    const pb = await S.deriveBits({ name: "PBKDF2", hash: "SHA-256", salt, iterations: 1000 }, pk, 512);
    out.push({
      curve,
      aPkcs8: hex(await S.exportKey("pkcs8", ka.privateKey)), aRaw: hex(await S.exportKey("raw", ka.publicKey)),
      aSpki: hex(await S.exportKey("spki", ka.publicKey)), aJwk: await S.exportKey("jwk", ka.privateKey),
      bRaw: hex(await S.exportKey("raw", kb.publicKey)), shared: hex(shared),
      sPkcs8: hex(await S.exportKey("pkcs8", ks.privateKey)), sRaw: hex(await S.exportKey("raw", ks.publicKey)),
      msg: hex(msg), sig: hex(sig),
      key: hex(key), iv: hex(iv), aad: hex(aad), pt: hex(pt), ct: hex(ct),
      ikm: hex(ikm), salt: hex(salt), info: hex(info), hkdf: hex(hkdf), pw: hex(pw), pbkdf2: hex(pb),
    });
  }
  return out;
}

// перевірка того, що зробив nx: його підписи й шифротексти має прийняти WebCrypto
async function check(cases, res) {
  let bad = 0;
  for (let i = 0; i < cases.length; i++) {
    const c = cases[i], r = res[i];
    const pub = await S.importKey("raw", unhex(c.sRaw), { name: "ECDSA", namedCurve: c.curve }, false, ["verify"]);
    if (!(await S.verify({ name: "ECDSA", hash: HASH[c.curve] }, pub, unhex(r.mySig), unhex(c.msg)))) { console.log(`#${i}: WebCrypto не прийняв підпис nx`); bad++; }
    const ak = await S.importKey("raw", unhex(c.key), "AES-GCM", false, ["decrypt"]);
    try {
      const pt = await S.decrypt({ name: "AES-GCM", iv: unhex(r.myIv), additionalData: unhex(c.aad) }, ak, unhex(r.myCt));
      if (hex(pt) !== c.pt) { console.log(`#${i}: AES-GCM nx -> WebCrypto: інший текст`); bad++; }
    } catch { console.log(`#${i}: WebCrypto не розшифрував AES-GCM від nx`); bad++; }
    // pkcs8 від nx WebCrypto імпортує, і він дає той самий відкритий ключ
    const imp = await S.importKey("pkcs8", unhex(r.myPkcs8), { name: "ECDH", namedCurve: c.curve }, true, ["deriveBits"]);
    const jwk = await S.exportKey("jwk", imp);
    if (jwk.d !== c.aJwk.d || jwk.x !== c.aJwk.x) { console.log(`#${i}: pkcs8 від nx - не той ключ`); bad++; }
  }
  return bad;
}

if (process.argv[2] === "--check") {
  const cases = JSON.parse(readFileSync(process.argv[3], "utf8"));
  const res = JSON.parse(readFileSync(process.argv[4], "utf8"));
  const bad = await check(cases, res);
  console.log(bad ? `❌ WebCrypto не прийняв ${bad}` : `ok ${cases.length}`);
  process.exit(bad ? 1 : 0);
} else {
  seed = parseInt(process.argv[3] || "1");
  console.log(JSON.stringify(await gen(parseInt(process.argv[2] || "30"))));
}
