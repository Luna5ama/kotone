# Reuse the Kotone host headers and SDK. Keep both test binaries in an isolated directory.
param(
    [Parameter(Mandatory)] [string]$Root,
    [Parameter(Mandatory)] [string]$Instrument,
    [Parameter(Mandatory)] [string]$Out
)
$ErrorActionPreference = 'Stop'
(Get-Process -Id $PID).PriorityClass = 'Idle'
$Root = (Resolve-Path -LiteralPath $Root).Path
$Instrument = (Resolve-Path -LiteralPath $Instrument).Path
$Headers = Join-Path $Root 'build/host'
$Cache = Get-Content -LiteralPath (Join-Path $Headers 'CMakeCache.txt')
$Clap = ($Cache | Select-String '^CLAP_SDK_ROOT:PATH=').Line.Split('=', 2)[1]
$Wt = ($Cache | Select-String '^WASMTIME_ROOT:PATH=').Line.Split('=', 2)[1]
$Native = (New-Item -ItemType Directory -Force -Path (Join-Path $Out 'native')).FullName
$Wasm = (New-Item -ItemType Directory -Force -Path (Join-Path $Out 'wasm')).FullName
if (Test-Path -LiteralPath "$Wasm/LLVM-C.dll") { throw 'Wasm test folder already contains LLVM-C.dll' }
Copy-Item -LiteralPath "$Root/build/dist/LLVM-C.dll" -Destination $Native
Copy-Item -LiteralPath "$Root/build/dist/Kotone.vst3" -Destination $Wasm
Push-Location -LiteralPath $Native
try {
    $Flags = @(
        '-std=c++20','-O2','-Wno-pragma-pack','-DNOMINMAX','-D_CRT_SECURE_NO_WARNINGS',
        '-DWASM_API_EXTERN=','-DWASI_API_EXTERN=','-fms-runtime-lib=static',
        "-I$Root/src","-I$Headers","-I$Clap/include","-I$Wt/include",
        "$PSScriptRoot/runtime_test.cpp","$Wt/lib/wasmtime.lib",
        '-lws2_32','-ladvapi32','-luserenv','-lntdll','-lshell32','-lole32','-lbcrypt',
        '-o',"$Native/test.exe"
    )
    & clang++ @Flags
    if ($LASTEXITCODE) { throw 'Could not compile the runtime test' }
    Copy-Item -LiteralPath "$Native/test.exe" -Destination "$Wasm/test.exe"
    & "$Native/test.exe" $Instrument llvm
    if ($LASTEXITCODE) { throw 'LLVM runtime test failed' }
    & "$Wasm/test.exe" $Instrument wasm
    if ($LASTEXITCODE) { throw 'Wasm runtime test failed' }
} finally {
    Pop-Location
}
