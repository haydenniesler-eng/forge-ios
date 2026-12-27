$ErrorActionPreference = "Stop"

$Root  = "C:\Users\hayde\Documents\files - forge\forge-source\forge\android"
$Forge = "C:\Users\hayde\Documents\files - forge\forge-source\forge"
$Sdk   = "C:\Android"
$Ndk   = "$Sdk\ndk\26.3.11579264"
$Bt    = "$Sdk\build-tools\34.0.0"
$Cmake = "$Sdk\cmake\3.22.1\bin\cmake.exe"
$Ninja = "$Sdk\cmake\3.22.1\bin\ninja.exe"
$Java  = (Get-ChildItem "C:\Program Files\Microsoft" -Directory -Filter "jdk-17*" | Select-Object -First 1 -ExpandProperty FullName)
$env:JAVA_HOME = $Java
$env:PATH = "$Java\bin;$env:PATH"

$Out = "$Root\out"
Remove-Item $Out -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $Out | Out-Null

# 1. Build both libforge_player.so and libforge_editor.so for arm64-v8a & x86_64
foreach ($abi in @("arm64-v8a", "x86_64")) {
    Write-Host "=== Building Forge Player & Editor Mobile for $abi ==="
    $bdir = "$Out\build_$abi"
    & $Cmake -S $Root -B $bdir -G Ninja `
        "-DCMAKE_MAKE_PROGRAM=$Ninja" `
        "-DCMAKE_TOOLCHAIN_FILE=$Ndk\build\cmake\android.toolchain.cmake" `
        "-DANDROID_ABI=$abi" `
        "-DANDROID_PLATFORM=android-24" `
        "-DCMAKE_BUILD_TYPE=Release"
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed for $abi" }
    & $Cmake --build $bdir --parallel
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed for $abi" }
}

# 2. Ensure debug keystore exists
$ks = "$Root\debug.keystore"
if (-not (Test-Path $ks)) {
    & "$Java\bin\keytool.exe" -genkeypair -v -keystore $ks -alias androiddebugkey `
        -keyalg RSA -keysize 2048 -validity 10000 `
        -storepass android -keypass android -dname "CN=Forge,O=Forge,C=US"
    if ($LASTEXITCODE -ne 0) { throw "keytool failed" }
}

Add-Type -AssemblyName System.IO.Compression.FileSystem

function Package-Apk($name, $libName, $manifest, $resDir, $outApk) {
    Write-Host "=== Packaging $name ==="
    $resZip = "$Out\res_$name.zip"
    $uns    = "$Out\unsigned_$name.apk"
    $ali    = "$Out\aligned_$name.apk"
    & "$Bt\aapt2.exe" compile --dir $resDir -o $resZip
    if ($LASTEXITCODE -ne 0) { throw "aapt2 compile failed for $name" }
    & "$Bt\aapt2.exe" link -o $uns -I "$Sdk\platforms\android-34\android.jar" --manifest $manifest $resZip
    if ($LASTEXITCODE -ne 0) { throw "aapt2 link failed for $name" }
    $zip = [System.IO.Compression.ZipFile]::Open($uns, "Update")
    foreach ($abi in @("arm64-v8a", "x86_64")) {
        $so = "$Out\build_$abi\$libName"
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $so, "lib/$abi/$libName", "Optimal") | Out-Null
    }
    $zip.Dispose()
    & "$Bt\zipalign.exe" -f -p 4 $uns $ali
    if ($LASTEXITCODE -ne 0) { throw "zipalign failed for $name" }
    & "$Bt\apksigner.bat" sign --ks $ks --ks-pass pass:android --key-pass pass:android --out $outApk $ali
    if ($LASTEXITCODE -ne 0) { throw "apksigner failed for $name" }
}

Package-Apk "player" "libforge_player.so" "$Root\AndroidManifest_player.xml" "$Root\res_player" "$Forge\forge-player-mobile.apk"
Package-Apk "editor" "libforge_editor.so" "$Root\AndroidManifest_editor.xml" "$Root\res_editor" "$Forge\forge-editor-mobile.apk"

Get-Item "$Forge\forge-player-mobile.apk", "$Forge\forge-editor-mobile.apk" | Select-Object FullName, @{Name="SizeMB";Expression={[math]::Round($_.Length/1MB,2)}}
