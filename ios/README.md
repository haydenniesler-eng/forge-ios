# Forge iOS (Unsigned IPA for Sideloadly)

Because iOS apps can only be compiled with **macOS + Xcode**, Forge builds unsigned `.ipa` files using GitHub Actions (`macos-latest`) and installs onto your iPhone via **Sideloadly** on Windows.

## Build & Sideload Steps

1. **Push this repository to GitHub** (a free public or private repo works).
2. Open the **Actions** tab on GitHub → run **Build Forge iOS IPAs**.
3. When it finishes, download the **`forge-ios-ipas`** artifact containing:
   - `ForgePlayer.ipa`
   - `ForgeEditor.ipa`
4. Open **Sideloadly** on Windows, plug in your iPhone via USB (with Apple's web versions of **iTunes** and **iCloud** installed), drag in `ForgePlayer.ipa` or `ForgeEditor.ipa`, enter your Apple ID, and click **Start**.
5. On your iPhone: go to **Settings → General → VPN & Device Management** to trust your developer certificate, and enable **Developer Mode** under **Settings → Privacy & Security** if prompted (iOS 16+).
