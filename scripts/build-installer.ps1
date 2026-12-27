# Builds the Windows installer: out\Grammatik-Setup-<version>.exe
# Requires Visual Studio 2022 and CMake. Inno Setup is downloaded into the build folder.
$ErrorActionPreference = 'Stop'
$root  = Split-Path $PSScriptRoot
$build = Join-Path $root 'build-portable'
$stage = Join-Path $build 'stage'

$cmakeText = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmakeText -notmatch 'project\(grammatik VERSION ([\d.]+)') { throw 'Version not found in CMakeLists.txt' }
$version = $Matches[1]

# ---- app: any x64 CPU, llama.cpp as DLLs ----
cmake -S $root -B $build -G 'Visual Studio 17 2022' -A x64 -DGRAMMATIK_PORTABLE=ON
if ($LASTEXITCODE) { throw 'CMake configure failed' }
cmake --build $build --config Release --parallel --target grammatik
if ($LASTEXITCODE) { throw 'Build failed' }

# ---- staging: app + llama.cpp + Visual C++ runtime ----
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory $stage | Out-Null
$bin = Join-Path $build 'bin\Release'
Copy-Item (Join-Path $bin 'grammatik.exe') $stage
Copy-Item (Join-Path $bin 'ggml*.dll'), (Join-Path $bin 'llama*.dll') $stage
Copy-Item (Join-Path $root 'third_party\llama.cpp\LICENSE') (Join-Path $stage 'LICENSE-llama.cpp.txt')

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -version '[17,18)' -property installationPath
$redist = Get-ChildItem (Join-Path $vs 'VC\Redist\MSVC') -Directory |
    Where-Object { $_.Name -match '^\d+(\.\d+)+$' -and (Test-Path (Join-Path $_.FullName 'x64\Microsoft.VC143.CRT')) } |
    Sort-Object { [version]$_.Name } | Select-Object -Last 1
if (-not $redist) { throw 'Visual C++ redistributable files not found' }
foreach ($dll in 'CRT\msvcp140.dll', 'CRT\vcruntime140.dll', 'CRT\vcruntime140_1.dll', 'OpenMP\vcomp140.dll') {
    Copy-Item (Join-Path $redist.FullName "x64\Microsoft.VC143.$dll") $stage
}

# ---- Inno Setup (pinned) ----
$innoVersion = '6.7.3'
$innoHash = 'F780898E402FF80612CC8D9FCB8C6E02932BD1CB4C900FFDAA31F9341CFB49F4'
$inno = Join-Path $build "innosetup-$innoVersion"
if (-not (Test-Path (Join-Path $inno 'tools\ISCC.exe'))) {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $zip = "$inno.zip"
    (New-Object Net.WebClient).DownloadFile(
        "https://api.nuget.org/v3-flatcontainer/tools.innosetup/$innoVersion/tools.innosetup.$innoVersion.nupkg", $zip)
    if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $innoHash) { throw 'Inno Setup download: wrong SHA-256' }
    Expand-Archive $zip $inno -Force
}

& (Join-Path $inno 'tools\ISCC.exe') /Qp "/DAppVersion=$version" "/DStageDir=$stage" "/O$(Join-Path $root 'out')" (Join-Path $root 'installer\grammatik.iss')
if ($LASTEXITCODE) { throw 'Inno Setup failed' }
Get-Item (Join-Path $root "out\Grammatik-Setup-$version.exe")
