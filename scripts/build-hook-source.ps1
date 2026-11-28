param(
    [Parameter(Mandatory = $true)][string]$SourceRoot,
    [Parameter(Mandatory = $true)][string]$OutputDir,
    [switch]$LiveIntegrationOverlay,
    [switch]$LiveContextReader,
    [switch]$LiveInventoryPump
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if (Test-Path $OutputDir) { throw 'Output directory must not exist' }
New-Item -ItemType Directory $OutputDir | Out-Null
Start-Transcript -Path "$OutputDir/build-transcript.txt"
function Invoke-Checked([string]$Tool, [string[]]$Arguments) {
    Write-Host "RUN: $Tool $($Arguments -join ' ')"
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Tool failed with exit $LASTEXITCODE" }
}
try {
    # Record the mutable hosted image; compiler family and SDK are constrained.
    $vswhere = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe"
    $vs = & $vswhere -latest -version '[17.0,18.0)' -products '*' -property installationPath
    if (-not $vs) { throw 'Visual Studio 2022 is required' }
    $vcvars = Join-Path $vs 'VC/Auxiliary/Build/vcvarsall.bat'
    # A batch file avoids cmd.exe/PowerShell nested quoting of Program Files.
    $environmentBatch = "$OutputDir/initialize-toolchain.cmd"
    "@call `"$vcvars`" x64 10.0.26100.0 -vcvars_ver=14.44.35207 >nul`r`n@if errorlevel 1 exit /b 1`r`n@set" |
        Set-Content -Encoding ascii $environmentBatch
    $variables = & cmd.exe /d /c $environmentBatch
    if ($LASTEXITCODE -ne 0) { throw 'Cannot initialize pinned v143 14.44 x64/SDK 26100' }
    foreach ($line in $variables) {
        if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process') }
    }
    Write-Host "Selected compiler=$env:VCToolsVersion SDK=$env:WindowsSDKVersion"
    if ($env:VCToolsVersion.TrimEnd('\') -ne '14.44.35207' -or $env:WindowsSDKVersion.TrimEnd('\') -ne '10.0.26100.0') {
        throw 'Unexpected compiler/SDK selected'
    }
    $inputs = [ordered]@{
        sourceCommit = 'f677830c7c46115f66846dcc829dc322f523c427'
        sourceTag = '1.5.9816.11710'
        runnerImage = $env:ImageOS
        runnerImageVersion = $env:ImageVersion
        visualStudio = (& $vswhere -latest -version '[17.0,18.0)' -products '*' -property installationVersion)
        platformToolset = 'v143'
        vcToolsVersion = $env:VCToolsVersion
        windowsSdkVersion = $env:WindowsSDKVersion
        compilerPath = (Get-Command cl.exe).Source
        compilerSha256 = (Get-FileHash (Get-Command cl.exe).Source).Hash.ToLowerInvariant()
        linkerSha256 = (Get-FileHash (Get-Command link.exe).Source).Hash.ToLowerInvariant()
        msbuildPath = (Get-Command MSBuild.exe).Source
        boostVersion = '1.78.0'
        boostUrl = 'https://archives.boost.io/release/1.78.0/source/boost_1_78_0.zip'
        boostSha256 = 'f22143b5528e081123c3c5ed437e92f648fe69748e95fa6e2bd41484e2986cc3'
        detoursVersion = '4.0.1'
        configuration = 'Release|x64'
        RuntimeLibrary = 'MultiThreaded'
        note = 'Explicit v140 to v143 retarget; no source-code changes or byte-identity claim.'
    }
    $inputs | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 "$OutputDir/build-inputs.json"
    & cl.exe /Bv 2>&1 | Out-File "$OutputDir/compiler-version.txt"
    & MSBuild.exe -version | Out-File "$OutputDir/msbuild-version.txt"

    $scratch = New-Item -ItemType Directory "$OutputDir/source"
    Copy-Item "$SourceRoot/HookDll" "$scratch/HookDll" -Recurse
    if ($LiveInventoryPump) { $LiveContextReader = $true }
    if ($LiveIntegrationOverlay -or $LiveContextReader) {
        $overlayArguments = @("$PSScriptRoot/prepare-live-hook.py", "$scratch")
        if ($LiveContextReader) { $overlayArguments += '--context-reader' }
        if ($LiveInventoryPump) { $overlayArguments += '--inventory-pump' }
        Invoke-Checked python $overlayArguments
        $inputs.liveIntegrationOverlay = $(if ($LiveContextReader) { 'qualified-context-reader-probe' } else { 'dormant-protocol-v2-core' })
        $inputs | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 "$OutputDir/build-inputs.json"
        if ($LiveContextReader) {
            $adapterSources = @("$scratch/HookDll/Hook/LiveContextReader.cpp")
            if ($LiveInventoryPump) { $adapterSources += @("$scratch/HookDll/Hook/LiveReadPump.cpp", "$scratch/HookDll/Hook/LiveActionHost.cpp") }
            Invoke-Checked cl.exe (@('/nologo', '/std:c++14', '/EHsc', '/W4', '/DWIN32_LEAN_AND_MEAN',
                "/I$scratch/HookDll/Hook", "$PSScriptRoot/../tests/windows_context_reader_test.cpp",
                "/Fe:$OutputDir/context-adapter-test.exe", "/Fo:$OutputDir/") + $adapterSources + @('/link', 'ole32.lib', 'advapi32.lib'))
            Invoke-Checked "$OutputDir/context-adapter-test.exe" @()
            if ($LiveInventoryPump) {
                Invoke-Checked cl.exe @('/nologo', '/std:c++14', '/EHsc', '/W4', '/DWIN32_LEAN_AND_MEAN',
                    "/I$scratch/HookDll/Hook", "$PSScriptRoot/../tests/windows_live_pump_test.cpp",
                    "$scratch/HookDll/Hook/LiveReadPump.cpp", "/Fe:$OutputDir/live-pump-test.exe", "/Fo:$OutputDir/", '/link', 'ole32.lib', 'advapi32.lib')
                Invoke-Checked "$OutputDir/live-pump-test.exe" @()
                Invoke-Checked cl.exe @('/nologo', '/std:c++14', '/EHsc', '/W4', '/MT', '/DWIN32_LEAN_AND_MEAN',
                    "/I$scratch/HookDll/Hook", "$PSScriptRoot/../tests/windows_inventory_actions_test.cpp",
                    "$PSScriptRoot/../hook/modules/InventoryActions.cpp", "/Fe:$OutputDir/inventory-actions-test.exe", "/Fo:$OutputDir/", '/link', 'ole32.lib', 'advapi32.lib')
                Invoke-Checked "$OutputDir/inventory-actions-test.exe" @()
                Invoke-Checked cl.exe @('/nologo', '/std:c++14', '/EHsc', '/W4', '/LD', '/MT', '/DWIN32_LEAN_AND_MEAN',
                    "/I$scratch/HookDll/Hook", "$PSScriptRoot/../hook/modules/InventoryActions.cpp",
                    "/Fe:$OutputDir/InventoryActions.dll", "/Fo:$OutputDir/inventory-actions.obj")
            }
        }
    }
    # Eliminate the shipped library from search paths and rebuild Detours.
    Remove-Item "$scratch/HookDll/Detours-master/x64" -Recurse -Force
    Push-Location "$scratch/HookDll/Detours-master/src"
    try { Invoke-Checked nmake.exe @('/nologo', 'DETOURS_TARGET_PROCESSOR=X64') }
    finally { Pop-Location }
    $detours = "$scratch/HookDll/Detours-master/lib.X64/detours.lib"
    if (-not (Test-Path $detours)) { throw 'Missing source-built Detours library' }
    (Get-FileHash $detours).Hash | Set-Content "$OutputDir/detours-sha256.txt"

    $archive = "$OutputDir/boost_1_78_0.zip"
    Write-Host 'PHASE: Download checksum-pinned Boost ZIP (timeout 300 seconds)'
    Invoke-WebRequest $inputs.boostUrl -OutFile $archive -TimeoutSec 300
    if ((Get-FileHash $archive).Hash.ToLowerInvariant() -ne $inputs.boostSha256) { throw 'Boost source checksum mismatch' }
    $extractor = "$env:ProgramFiles/7-Zip/7z.exe"
    if (-not (Test-Path $extractor)) { throw 'Native 7-Zip is required' }
    $inputs.extractorPath = $extractor
    $inputs.extractorSha256 = (Get-FileHash $extractor).Hash.ToLowerInvariant()
    $inputs | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 "$OutputDir/build-inputs.json"
    Write-Host 'PHASE: Native 7-Zip extraction (timeout 300 seconds)'
    $extract = Start-Process -FilePath $extractor -ArgumentList @('x', '-y', '-bsp0', "`"$archive`"", "`"-o$OutputDir`"") -PassThru -NoNewWindow `
        -RedirectStandardOutput "$OutputDir/boost-extract.stdout.txt" -RedirectStandardError "$OutputDir/boost-extract.stderr.txt"
    if (-not $extract.WaitForExit(300000)) {
        $extract.Kill($true)
        $extract.WaitForExit()
        throw 'Boost extraction exceeded 300 seconds; inspect boost-extract logs'
    }
    Get-Content "$OutputDir/boost-extract.stdout.txt"
    Get-Content "$OutputDir/boost-extract.stderr.txt"
    if ($extract.ExitCode -ne 0) { throw "Boost extraction failed: $($extract.ExitCode)" }
    Write-Host 'PHASE: Build Boost libraries from extracted source'
    $boost = "$OutputDir/boost_1_78_0"
    Push-Location $boost
    try {
        Invoke-Checked cmd.exe @('/d', '/c', 'bootstrap.bat', 'vc143')
        Invoke-Checked './b2.exe' @('toolset=msvc-14.3', 'address-model=64', 'variant=release',
            'link=static', 'runtime-link=static', 'threading=multi', 'cxxstd=14',
            '--with-filesystem', '--with-system', '--with-thread', '--with-date_time',
            '--with-chrono', '--with-atomic', '-j2', 'stage')
    }
    finally { Pop-Location }
    Get-ChildItem "$boost/stage/lib/*.lib" | Get-FileHash | Select-Object Path, Hash |
        ConvertTo-Json | Set-Content -Encoding utf8 "$OutputDir/boost-library-hashes.json"

    $project = "$scratch/HookDll/Hook/Custom.vcxproj"
    [xml]$xml = Get-Content $project
    $ns = New-Object System.Xml.XmlNamespaceManager($xml.NameTable)
    $ns.AddNamespace('m', 'http://schemas.microsoft.com/developer/msbuild/2003')
    $releaseX64Compile = $xml.SelectSingleNode('//m:ItemDefinitionGroup[contains(@Condition,"Release|x64")]/m:ClCompile', $ns)
    if (-not $releaseX64Compile) { throw 'Release|x64 compiler settings are missing' }
    $releaseX64Compile.RuntimeLibrary = 'MultiThreaded'
    # Build copy only: replace developer-machine paths with controlled inputs.
    foreach ($node in @($xml.SelectNodes('//m:IncludePath|//m:LibraryPath', $ns))) { $node.ParentNode.RemoveChild($node) | Out-Null }
    $group = $xml.CreateElement('PropertyGroup', $xml.DocumentElement.NamespaceURI)
    foreach ($entry in @{
        IncludePath = "$boost;$scratch\HookDll\Detours-master\src;`$(VC_IncludePath);`$(WindowsSDK_IncludePath)"
        LibraryPath = "$boost\stage\lib;$scratch\HookDll\Detours-master\lib.X64;`$(VC_LibraryPath_x64);`$(WindowsSDK_LibraryPath_x64)"
    }.GetEnumerator()) {
        $node = $xml.CreateElement($entry.Key, $xml.DocumentElement.NamespaceURI)
        $node.InnerText = $entry.Value
        $group.AppendChild($node) | Out-Null
    }
    $target = $xml.SelectSingleNode('//m:Import[contains(@Project,"Microsoft.Cpp.targets")]', $ns)
    $xml.DocumentElement.InsertBefore($group, $target) | Out-Null
    $xml.Save($project)
    Copy-Item $project "$OutputDir/build-project.vcxproj"
    New-Item -ItemType Directory "$OutputDir/empty-user" | Out-Null
    Invoke-Checked MSBuild.exe @($project, '-t:Rebuild', '-m:2', '-nologo',
        '-p:Configuration=Release', '-p:Platform=x64', '-p:PlatformToolset=v143',
        "-p:VCToolsVersion=$($env:VCToolsVersion)", '-p:WindowsTargetPlatformVersion=10.0.26100.0',
        "-p:UserRootDir=$OutputDir\empty-user\", "-p:OutDir=$OutputDir\out\",
        "-p:IntDir=$OutputDir\obj\", "-bl:$OutputDir/hook-build.binlog")
    $dll = "$OutputDir/out/ItemAssistantHook_x64.dll"
    if (-not (Test-Path $dll)) { throw 'Missing expected hook artifact' }
    Copy-Item $dll "$OutputDir/ItemAssistantHook_x64.dll"
    Copy-Item "$SourceRoot/LICENSE" "$OutputDir/LICENSE-Item-Assistant"
    Copy-Item "$SourceRoot/HookDll/Detours-master/LICENSE.md" "$OutputDir/LICENSE-Detours"
    Copy-Item "$boost/LICENSE_1_0.txt" "$OutputDir/LICENSE-Boost"
    foreach ($kind in 'headers', 'exports', 'imports', 'dependents') {
        & dumpbin.exe "/$kind" $dll | Out-File "$OutputDir/dumpbin-$kind.txt"
        if ($LASTEXITCODE -ne 0) { throw "dumpbin $kind failed" }
    }
}
finally { Stop-Transcript }
