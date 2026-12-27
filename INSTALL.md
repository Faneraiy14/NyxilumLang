# Installing NyxilumLang

*[Українською](INSTALL.uk.md)*

Two ways. The first needs no .NET at all. The second is for working with the
language's own source code. Both work the same way on Windows, Linux, and Mac.

## Method 1 — prebuilt release (recommended)

**Windows** — download [`Nx-win-x64-setup.exe`](https://github.com/Faneraiy14/NyxilumNode/releases/latest/download/Nx-win-x64-setup.exe)
and click through. **Ubuntu / Debian** — [`Nx-linux-x64.deb`](https://github.com/Faneraiy14/NyxilumNode/releases/latest/download/Nx-linux-x64.deb).
**Any Linux or Mac** — one command, no sudo:

```bash
curl -fsSL https://raw.githubusercontent.com/Faneraiy14/NyxilumNode/main/install.sh | bash
```

Open a **new** terminal and check: `nx --version`. The block and code editor is `nx ide`, updates are
`nx update-self` (if you installed a `.deb` or `.pkg`, install the new package instead).

**By hand, without an installer.** The [release page](https://github.com/Faneraiy14/NyxilumNode/releases/latest) has archives:
`nx-win-x64.zip`, `nx-linux-x64.tar.gz`, `nx-linux-arm64.tar.gz`, `nx-osx-arm64.tar.gz`, `nx-osx-x64.tar.gz`. Extract one into any
folder and run `install-nx.ps1` from there (Windows: right-click → "Run with PowerShell") or `bash install-nx.sh`
(Linux/Mac). If PowerShell refuses to run scripts:
`Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass`, then try again.

### If Windows shows "Windows protected your PC"

The installer isn't signed with a paid certificate, so SmartScreen may flag it on
first run. Click the small **"More info"** link at the top of the window,
then **"Run anyway"**.

## Method 2 — from source

This method builds the frozen C# implementation (`src/`). The new `nx` builds from
source without .NET — see [Quick Start](README.md#quick-start) in the README.

Requires the [.NET SDK 10](https://dotnet.microsoft.com/download) — the SDK
itself is cross-platform and installs the same way on Windows, Linux, and Mac.

```bash
git clone https://github.com/Faneraiy14/NyxilumLang.git
cd NyxilumLang
dotnet build src/NyxilumLang -f net10.0 -p:EnableWindowsTargeting=true
```

(The csproj multi-targets `net10.0-windows;net10.0` — on Linux/Mac, without
`-f net10.0 -p:EnableWindowsTargeting=true` the build fails with NETSDK1100.)

From here — the same install script as in Method 1 sits right in the
repository root and finds the freshly built binary on its own:

```powershell
# Windows
powershell -ExecutionPolicy Bypass -File install-nx.ps1
```

```bash
# Linux/Mac
bash install-nx.sh
```

Then the same as before — a new terminal window, `nx --version`.

Rebuild the project (`dotnet build`) and the `nx` command picks up the new
version automatically, no need to rerun the install script.

Graphics (`createCanvas`, etc.) only works on Windows — it runs on Windows
Forms, which doesn't exist outside Windows. GUI (`guiWindow`, etc.) on
Linux/Mac goes through a built-in X11 implementation.
The rest of the language (compiler, VM, almost the entire standard library)
works the same on all three platforms.

## Your first program

Create a file `hello.nx`:

```nx
func main() {
    print("Hello, NyxilumLang!")
}
```

Run it:

```bash
nx hello.nx
```

## Libraries

```bash
nx install owner/repo
```

Pulls a public GitHub repo that has `main.nx` at its root. Details in the
["Package Manager"](README.md#package-manager) section of the main README.

## If something's not working

| Problem | Cause |
|---|---|
| `nx` isn't recognized as a command | The terminal was opened before installing — close it and open a new one |
| `dotnet build` says the SDK wasn't found | .NET SDK isn't installed, or the terminal needs to be restarted after installing it |
| SmartScreen blocks the run (Windows) | Normal for unsigned `.exe` files — "More info" → "Run anyway" |
| The script refuses to run in PowerShell | `Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass`, then try again |
| `bash install-nx.sh` says "not found" | The binary isn't next to the script and wasn't built — see Method 1, "By hand", or Method 2 |
