# Hermetic tests for install.ps1. All fixtures are generated under TUITUBE_TEST_ROOT.
# On non-Windows hosts this prints an explicit skip message and exits 0.
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$script:TestDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$script:RepoRoot = Split-Path -Parent (Split-Path -Parent $script:TestDir)
$script:Installer = Join-Path $script:RepoRoot 'install.ps1'
$script:Pass = 0
$script:Fail = 0
$script:Case = $null
$script:LastOut = $null
$script:LastErr = $null

function Write-Ok([string]$Label) {
    $script:Pass++
    [Console]::Out.WriteLine("ok $($script:Pass) - $Label")
}

function Write-NotOk([string]$Label) {
    $script:Fail++
    [Console]::Error.WriteLine("not ok $($script:Pass + $script:Fail) - $Label")
}

function Assert-True([string]$Label, [bool]$Condition) {
    if ($Condition) { Write-Ok $Label } else { Write-NotOk $Label }
}

function Assert-Equal([string]$Label, [string]$Expected, [string]$Actual) {
    if ($Expected -ceq $Actual) {
        Write-Ok $Label
    } else {
        Write-NotOk "$Label (expected [$Expected], got [$Actual])"
    }
}

function Assert-Exit([string]$Label, [int]$Expected, [scriptblock]$Action) {
    $global:LASTEXITCODE = 0
    try {
        $result = & $Action
        if ($result -is [int]) {
            $code = $result
        } else {
            $code = $global:LASTEXITCODE
        }
        if ($null -eq $code) { $code = 0 }
    } catch {
        $code = 1
    }
    if ($code -eq $Expected) {
        Write-Ok $Label
    } else {
        Write-NotOk "$Label (expected exit $Expected, got $code)"
        if ($script:LastOut -and (Test-Path -LiteralPath $script:LastOut)) {
            [IO.File]::ReadAllLines($script:LastOut) | Select-Object -First 80 | ForEach-Object { [Console]::Error.WriteLine("  out: $_") }
        }
        if ($script:LastErr -and (Test-Path -LiteralPath $script:LastErr)) {
            [IO.File]::ReadAllLines($script:LastErr) | Select-Object -First 80 | ForEach-Object { [Console]::Error.WriteLine("  err: $_") }
        }
    }
}

function Write-Executable([string]$Path, [string]$Body) {
    $parent = Split-Path -Parent $Path
    if (-not (Test-Path -LiteralPath $parent)) {
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
    }
    [IO.File]::WriteAllText($Path, $Body, (New-Object System.Text.UTF8Encoding($false)))
}

function New-TestZip([string]$ZipPath, [string]$Top, [hashtable]$Entries) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $parent = Split-Path -Parent $ZipPath
    if (-not (Test-Path -LiteralPath $parent)) {
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
    }
    if (Test-Path -LiteralPath $ZipPath) { Remove-Item -LiteralPath $ZipPath -Force }
    $stream = [IO.File]::Open($ZipPath, [IO.FileMode]::CreateNew)
    try {
        $zip = New-Object IO.Compression.ZipArchive($stream, [IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($name in $Entries.Keys) {
                $entry = $zip.CreateEntry("$Top/$name")
                $writer = New-Object IO.StreamWriter($entry.Open(), (New-Object System.Text.UTF8Encoding($false)))
                try { $writer.Write([string]$Entries[$name]) } finally { $writer.Dispose() }
            }
        } finally {
            $zip.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
}

function New-Release([string]$Version, [string]$Dir, [hashtable]$Overrides = @{}) {
    [IO.File]::WriteAllText((Join-Path (Split-Path -Parent $Dir) 'expected-version.txt'), $Version, (New-Object System.Text.UTF8Encoding($false)))
    $entries = [ordered]@{
        'tuitube.exe' = 'fixture exe'
        'tuitube.dll' = 'fixture dll'
        'tuitube.json' = '{"fixture":"' + $Version + '"}'
        'README.md' = '# fixture'
        'LICENSE' = 'MIT'
        'docs/CONFIGURATION.md' = '# config'
        'examples/tuitube.json' = '{}'
        'tuitube.ico' = 'fixture ico'
    }
    if ($script:ArchiveKind -eq 'bundled') {
        $entries['mpv.exe'] = 'fixture mpv'
        $entries['yt-dlp.exe'] = 'fixture ytdlp'
        $entries['runtime.dll'] = 'fixture runtime'
        # Mirrors CI: PLUGIN-DEPS.txt lists exactly the runtime DLLs the mpv
        # plugin needs (mpv.exe/mpv-adjacent DLLs must not be swept into mpv's
        # scripts directory by the installer).
        $entries['PLUGIN-DEPS.txt'] = "runtime.dll`n"
        $top = 'tuitube-windows-x64-bundled'
        $zip = Join-Path $Dir 'tuitube-windows-x64-bundled.zip'
    } else {
        $top = 'tuitube-windows-x64'
        $zip = Join-Path $Dir 'tuitube-windows-x64.zip'
    }
    foreach ($name in $Overrides.Keys) {
        if ($null -eq $Overrides[$name]) { $entries.Remove($name) }
        else { $entries[$name] = $Overrides[$name] }
    }
    New-TestZip $zip $top $entries
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText((Join-Path $Dir 'SHA256SUMS.txt'), "$hash  $(Split-Path -Leaf $zip)`n")
}

function Set-TestEnv([string]$CaseDir) {
    $env:TUITUBE_TEST_ROOT = Join-Path $CaseDir 'root'
    $env:TUITUBE_FALLBACK_TAG = $null
    $env:TUITUBE_YTDLP_VERSION = $null
    $env:TUITUBE_RELEASE_BASE_URL = $null
    $env:TUITUBE_RELEASE_BASE_URL = 'file://' + (Join-Path $CaseDir 'release')
    $env:TUITUBE_RELEASES_API_URL = 'file://' + (Join-Path $CaseDir 'releases.json')
    $env:TUITUBE_RELEASES_ATOM_URL = 'file://' + (Join-Path $CaseDir 'releases.atom')
    $env:TUITUBE_YTDLP_BASE_URL = 'file://' + (Join-Path $CaseDir 'ytdlp')
    $env:TUITUBE_YTDLP_SUMS_URL = 'file://' + (Join-Path $CaseDir 'ytdlp/SHA2-256SUMS')
    $env:TUITUBE_TEST_SMOKE_COMMAND = $null
    $env:TUITUBE_TEST_SMOKE_INSTALLED_ONLY = $null
    $env:TUITUBE_TEST_APP_PROBE = $null
    $env:TUITUBE_TEST_NONINTERACTIVE = $null
    $env:TUITUBE_TEST_FORCE_PROMPT = $null
    $env:TUITUBE_TEST_PROMPT_INPUT = $null
}

function Invoke-Installer([string[]]$Arguments) {
    $oldNonInteractive = $env:TUITUBE_TEST_NONINTERACTIVE
    try {
        $env:TUITUBE_TEST_NONINTERACTIVE = '1'
        return (Invoke-InstallerRaw $Arguments)
    } finally {
        $env:TUITUBE_TEST_NONINTERACTIVE = $oldNonInteractive
    }
}

function Invoke-InstallerPrompt([string[]]$Arguments, [string[]]$InputLines) {
    $inputFile = Join-Path $script:Case 'prompt-input.txt'
    [IO.File]::WriteAllText($inputFile, (($InputLines | ForEach-Object { [string]$_ }) -join "`n") + "`n")
    $oldNonInteractive = $env:TUITUBE_TEST_NONINTERACTIVE
    $oldForcePrompt = $env:TUITUBE_TEST_FORCE_PROMPT
    $oldPromptInput = $env:TUITUBE_TEST_PROMPT_INPUT
    try {
        $env:TUITUBE_TEST_NONINTERACTIVE = $null
        $env:TUITUBE_TEST_FORCE_PROMPT = '1'
        $env:TUITUBE_TEST_PROMPT_INPUT = $inputFile
        return (Invoke-InstallerRaw $Arguments)
    } finally {
        $env:TUITUBE_TEST_NONINTERACTIVE = $oldNonInteractive
        $env:TUITUBE_TEST_FORCE_PROMPT = $oldForcePrompt
        $env:TUITUBE_TEST_PROMPT_INPUT = $oldPromptInput
    }
}

function Invoke-InstallerRaw([string[]]$Arguments) {
    $hostExe = 'powershell.exe'
    if (-not (Get-Command $hostExe -ErrorAction SilentlyContinue)) {
        $hostExe = (Get-Process -Id $PID).Path
    }
    $outFile = if ($script:Case) { Join-Path $script:Case 'out.txt' } else { [IO.Path]::GetTempFileName() }
    $errFile = if ($script:Case) { Join-Path $script:Case 'err.txt' } else { [IO.Path]::GetTempFileName() }
    $script:LastOut = $outFile
    $script:LastErr = $errFile
    $oldEap = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        & $hostExe -NoProfile -ExecutionPolicy Bypass -File $script:Installer @Arguments 1>$outFile 2>$errFile
        return [int]$LASTEXITCODE
    } finally {
        $ErrorActionPreference = $oldEap
    }
}

function Setup-Case([string]$Name) {
    $case = Join-Path $script:Root ("case-" + $Name)
    if (Test-Path -LiteralPath $case) { Remove-Item -LiteralPath $case -Recurse -Force }
    New-Item -ItemType Directory -Path (Join-Path $case 'root') -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $case 'release') -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $case 'ytdlp') -Force | Out-Null
    $script:Case = $case
    Set-TestEnv $case
    $script:ArchiveKind = 'bundled'
    $fakeBin = Join-Path $case 'fakebin'
    New-Item -ItemType Directory -Path $fakeBin -Force | Out-Null
    Write-Executable (Join-Path $fakeBin 'deno.cmd') ('@echo ran > "%TUITUBE_TEST_ROOT%\deno-ran"')
    [IO.File]::WriteAllText((Join-Path $fakeBin 'ffmpeg.cmd'), "@exit /b 0`r`n")
    # Host tools can trigger conflict checks or change the installer prompts.
    $env:PATH = Get-ScrubbedPath $case ''
    New-Release 'v0.1.0-test' (Join-Path $case 'release')
    New-AppProbe $case 'match' | Out-Null
    $releases = @(
        [ordered]@{
            tag_name = 'v0.1.0-test'
            published_at = '2026-01-02T00:00:00Z'
            draft = $false
            assets = @(
                [ordered]@{ name = 'tuitube-windows-x64-bundled.zip' },
                [ordered]@{ name = 'SHA256SUMS.txt' }
            )
        }
    )
    $releases += [ordered]@{
        tag_name = 'v0.1.1-1'
        published_at = '2026-01-03T00:00:00Z'
        draft = $false
        prerelease = $true
        assets = @(
            [ordered]@{ name = 'tuitube-windows-x64-bundled.zip' },
            [ordered]@{ name = 'SHA256SUMS.txt' }
        )
    }
    ConvertTo-Json -InputObject $releases -Depth 8 | Set-Content -LiteralPath (Join-Path $case 'releases.json') -Encoding UTF8
    [IO.File]::WriteAllText((Join-Path $case 'releases.atom'), '<feed><entry><link rel="alternate" href="https://github.com/TuiVibe/TuiTube/releases/tag/v0.1.0-test"/></entry></feed>')
    return $case
}

function Get-Manifest([string]$CaseDir) {
    $path = Join-Path $CaseDir 'root\AppData\Local\TuiTube\.tuitube-install.json'
    if (-not (Test-Path -LiteralPath $path)) { return $null }
    return [IO.File]::ReadAllText($path) | ConvertFrom-Json
}

function Test-Help {
    Setup-Case 'help' | Out-Null
    Assert-Exit 'help exits zero' 0 { Invoke-Installer @('-Help') }
}

function Test-DryRunNoWrite {
    $case = Setup-Case 'dry-run'
    $before = @(Get-ChildItem -LiteralPath (Join-Path $case 'root') -Recurse -Force | Select-Object -ExpandProperty FullName | Sort-Object)
    Assert-Exit 'dry run exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-DryRun') }
    $after = @(Get-ChildItem -LiteralPath (Join-Path $case 'root') -Recurse -Force | Select-Object -ExpandProperty FullName | Sort-Object)
    Assert-Equal 'dry run leaves test root unchanged' ($before -join '|') ($after -join '|')
}

function Test-StableReleaseSelection {
    $case = Setup-Case 'stable-release'
    Assert-Exit 'automatic install skips newer prerelease' 0 { Invoke-Installer @('-Yes') }
    Assert-Equal 'automatic version' 'v0.1.0-test' ([string](Get-Manifest $case).version)

    New-Release 'v0.1.1-1' (Join-Path $case 'release')
    New-AppProbe $case 'match' 'v0.1.1-1' | Out-Null
    Assert-Exit 'explicit prerelease pin succeeds' 0 { Invoke-Installer @('-Yes','-Version','v0.1.1-1') }
    Assert-Equal 'explicit version' 'v0.1.1-1' ([string](Get-Manifest $case).version)
}

function Test-StableAtomFallback {
    $case = Setup-Case 'stable-atom'
    Remove-Item -LiteralPath (Join-Path $case 'releases.json')
    New-Release 'v0.1.0' (Join-Path $case 'release')
    New-AppProbe $case 'match' 'v0.1.0' | Out-Null
    $feed = '<feed><entry><link href="https://github.com/TuiVibe/TuiTube/releases/tag/v0.1.1-1"/></entry><entry><link href="https://github.com/TuiVibe/TuiTube/releases/tag/v0.1.0"/></entry></feed>'
    [IO.File]::WriteAllText((Join-Path $case 'releases.atom'), $feed)
    Assert-Exit 'Atom install skips prerelease' 0 { Invoke-Installer @('-Yes') }
    Assert-Equal 'Atom stable version' 'v0.1.0' ([string](Get-Manifest $case).version)
}

function Test-HappyPath {
    $case = Setup-Case 'happy'
    Assert-Exit 'happy path exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    Assert-True 'app exe installed' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe'))
    Assert-True 'icon installed' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.ico') -PathType Leaf)
    Assert-True 'shim created' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\bin\tuitube.cmd'))
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True 'Start Menu shortcut created' (Test-Path -LiteralPath $launcherLnk -PathType Leaf)
    $expectedTarget = Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe'
    $shell = New-Object -ComObject WScript.Shell
    $sc = $shell.CreateShortcut($launcherLnk)
    Assert-Equal 'Start Menu shortcut target' $expectedTarget $sc.TargetPath
    Assert-Equal 'Start Menu shortcut workdir' (Join-Path $case 'root\AppData\Local\TuiTube') $sc.WorkingDirectory
    Assert-Equal 'Start Menu shortcut icon' ((Join-Path $case 'root\AppData\Local\TuiTube\tuitube.ico') + ',0') $sc.IconLocation
    [void][Runtime.InteropServices.Marshal]::ReleaseComObject($sc)
    [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shell)
    $pathRaw = [IO.File]::ReadAllText((Join-Path $case 'root\user-path.txt'))
    Assert-True 'PATH entry added' ($pathRaw -like '*TuiTube\bin*')
    $manifest = Get-Manifest $case
    Assert-Equal 'manifest version' 'v0.1.0-test' ([string]$manifest.version)
    $firstOut = [IO.File]::ReadAllText($script:LastOut)
    Assert-Equal 'fresh install prints one success result' '1' ([string]([regex]::Matches($firstOut, '\[success\] TuiTube v0.1.0-test installed successfully\.').Count))
    Assert-True 'fresh success appears after manifest commit' ($firstOut.IndexOf('[success]') -gt $firstOut.IndexOf('Saving installation details'))
    $before = $pathRaw
    Assert-Exit 'second install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $after = [IO.File]::ReadAllText((Join-Path $case 'root\user-path.txt'))
    Assert-Equal 'second install does not duplicate PATH' $before $after
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-Equal 'same-version install prints one current result' '1' ([string]([regex]::Matches($out, '\[success\] TuiTube v0.1.0-test is already installed; app files were not changed\.').Count))
    Assert-Exit 'forced same-version replacement exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-Force') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-Equal 'forced replacement reports reinstalled' '1' ([string]([regex]::Matches($out, '\[success\] TuiTube v0.1.0-test reinstalled successfully\.').Count))
}

function New-AppProbe([string]$CaseDir, [string]$Mode, [string]$Version = 'v0.1.0-test') {
    $path = Join-Path $CaseDir 'app-probe.ps1'
    $expectedFile = Join-Path $CaseDir 'expected-version.txt'
    # Match the '.staging.' infix literally; '\\\\.' would mean a backslash
    # followed by any character, which never matches 'TuiTube.staging.<guid>'.
    $installed = "`$args[0] -notmatch '\.staging\.'"
    $versionBody = if ($Mode -eq 'match') {
        $escapedFile = $expectedFile -replace "'", "''"
        "`$expected = [IO.File]::ReadAllText('$escapedFile').Trim()`r`nWrite-Output ('TuiTube ' + `$expected)`r`n"
    } elseif ($Mode -eq 'legacy') {
        "Write-Output 'Unknown option: --version'`r`nthrow 'unsupported version'`r`n"
    } elseif ($Mode -eq 'stale-installed') {
        "if ($installed) {`r`n  `$content = [IO.File]::ReadAllText(`$args[0])`r`n  if (`$content -eq 'stale exe') { Write-Output 'TuiTube v0.0.1-old' } else { Write-Output 'TuiTube $Version' }`r`n} else { Write-Output 'TuiTube $Version' }`r`n"
    } elseif ($Mode -eq 'stale-staged') {
        "if ($installed) { Write-Output 'TuiTube $Version' } else { Write-Output 'TuiTube v0.0.1-old' }`r`n"
    } elseif ($Mode -eq 'incompatible') {
        "Write-Output 'Unknown option: --version'`r`nthrow 'unsupported version'`r`n"
    } else {
        "Write-Output 'TuiTube $Version'`r`n"
    }
    $helpBody = if ($Mode -eq 'incompatible') {
        "Write-Output 'TuiTube fixture'`r`nreturn`r`n"
    } else {
        "Write-Output 'TuiTube fixture'; Write-Output '  --update'; Write-Output '  --uninstall'; return`r`n"
    }
    $helpTest = "`$args[1] -eq '--help'"
    $body = "if ($helpTest) {`r`n$helpBody}`r`n" + $versionBody
    [IO.File]::WriteAllText($path, $body, (New-Object System.Text.UTF8Encoding($false)))
    $env:TUITUBE_TEST_APP_PROBE = $path
    return $path
}

function Add-FakeMpv([string]$CaseDir) {
    $fakeBin = Join-Path $CaseDir 'fakebin'
    New-Item -ItemType Directory -Path $fakeBin -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $fakeBin 'mpv.cmd'), "@exit /b 0`r`n")
    $env:PATH = $fakeBin + ';' + $env:PATH
}

function Remove-FakeMpv([string]$CaseDir, [string]$OldPath) {
    $env:PATH = $OldPath
}

function Test-UpdateWithoutPriorInstall {
    $case = Setup-Case 'update-without-prior-install'
    Assert-Exit 'update mode without a prior install exits zero' 0 { Invoke-Installer @('-Update','-Version','v0.1.0-test') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-Equal 'first update invocation reports installed' '1' ([string]([regex]::Matches($out, '\[success\] TuiTube v0.1.0-test installed successfully\.').Count))
}

function Test-ManifestFailureNoSuccess {
    $case = Setup-Case 'manifest-failure'
    Add-DenoManagers $case
    $old = $env:TUITUBE_TEST_FAIL_BEFORE_MANIFEST
    try {
        $env:TUITUBE_TEST_FAIL_BEFORE_MANIFEST = '1'
        Assert-Exit 'failure before manifest commit exits 9' 9 { Invoke-Installer @('-Version','v0.1.0-test','-InstallDeno','-Yes') }
        Assert-True 'no Deno call before manifest commit' (-not (Test-Path (Join-Path $case 'packages.log')))
        $out = [IO.File]::ReadAllText($script:LastOut)
        Assert-True 'pre-manifest failure does not report success' (-not $out.Contains('[success]'))
        Assert-True 'pre-manifest failure rolls app back' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe')))
    } finally {
        $env:TUITUBE_TEST_FAIL_BEFORE_MANIFEST = $old
    }
}

function Test-FfmpegFailureKeepsAppSuccess {
    $case = Setup-Case 'ffmpeg-failure'
    Remove-Item -LiteralPath (Join-Path $case 'fakebin\ffmpeg.cmd') -Force -ErrorAction SilentlyContinue
    [IO.File]::WriteAllText((Join-Path $case 'fakebin\winget.cmd'), "@echo off`r`nexit /b 1`r`n")
    Assert-Exit 'optional ffmpeg failure leaves app install successful' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallFfmpeg','-Yes') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-Equal 'optional ffmpeg failure still reports app success' '1' ([string]([regex]::Matches($out, '\[success\] TuiTube v0.1.0-test installed successfully\.').Count))
    $err = [IO.File]::ReadAllText($script:LastErr)
    Assert-True 'optional ffmpeg failure remains visible on stderr' ($err.Contains('ffmpeg installation failed') -or $err.Contains('ffmpeg is not installed'))
    Assert-True 'installer does not claim ffmpeg installed' (-not ($out.Contains('ffmpeg installed at') -or $err.Contains('ffmpeg installed at')))
}

function Test-PromptDefaultsEnter {
    $case = Setup-Case 'prompt-defaults'
    # ffmpeg is present in fakebin, so the question order is: operation menu,
    # plugin, launcher, proceed — all Enter (defaults).
    Assert-Exit 'prompt defaults install exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','','','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'default prompt asks operation menu' ($out -like '*Choose your operation:*')
    Assert-True 'bundle-only prompt explains supplied mpv' ($out.Contains('The selected bundle includes mpv. Install the TuiTube plugin to browse YouTube inside mpv?'))
    Assert-True 'bundle-only prompt does not claim detection' (-not $out.Contains('mpv was found.'))
    Assert-True 'welcome explains defaults and cancellation' ($out.Contains('Press Enter to accept the first option; enter q to cancel.'))
    Assert-True 'default prompt asks launcher question' ($out -like '*Create a Start Menu shortcut for TuiTube?*')
    Assert-True 'default prompt prints installation summary' ($out.Contains('Installation summary:'))
    Assert-True 'success has blank line before result' ([regex]::IsMatch($out, '\r?\n\r?\n\[success\]'))
    Assert-True 'summary shows operation row' ($out.Contains('  Operation           Install'))
    Assert-True 'summary defaults plugin to Install' ($out.Contains('  mpv plugin          Install'))
    Assert-True 'summary shows shortcut row' ($out.Contains('  Start Menu shortcut Yes'))
    Assert-True 'default prompt asks proceed question' ($out.Contains('Proceed with installation?'))
    Assert-True 'default prompt installs plugin' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\main.dll') -PathType Leaf)
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True 'default prompt creates Start Menu shortcut' (Test-Path -LiteralPath $launcherLnk -PathType Leaf)
    Assert-Equal 'fresh install prints one success result' '1' ([string]([regex]::Matches($out, '\[success\] TuiTube v0.1.0-test installed successfully\.').Count))
    Assert-True 'fresh result includes actual location' ($out.Contains("  Location            $(Join-Path $case 'root\AppData\Local\TuiTube')"))
    Assert-True 'fresh result includes immediate PowerShell command' ($out.Contains("To start now: & '$(Join-Path $case 'root\AppData\Local\TuiTube\bin\tuitube.cmd')'"))
    Assert-True 'fresh result includes Start Menu shortcut path' ($out.Contains("  Start Menu shortcut $launcherLnk"))
    Assert-True 'summary explains retained data' ($out.Contains('User configuration, history and downloads are kept.'))
    Assert-True 'success includes app guidance' ($out.Contains('In TuiTube: F1 for shortcuts; Ctrl+, for Settings.'))
    Assert-True 'installed plugin includes F12 guidance' ($out.Contains('In mpv: F12 opens TuiTube.'))
    Assert-True 'bundle welcome names both tools' ($out.Contains('The bundled archive includes mpv and yt-dlp.'))
    Assert-True 'summary includes command path' ($out.Contains("  Command             $(Join-Path $case 'root\AppData\Local\TuiTube\bin\tuitube.cmd')"))
    $case = Setup-Case 'prompt-detected-mpv'
    Add-FakeMpv $case
    Assert-Exit 'detected mpv prompt exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','','','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'detected mpv prompt reports detection' ($out.Contains('mpv was found. Install the TuiTube plugin to browse YouTube inside mpv?'))
}

function Test-PromptPluginDeclined {
    $case = Setup-Case 'prompt-plugin-no'
    # Answers: menu=Enter, plugin=2 (Skip for now), launcher=Enter, proceed=Enter.
    Assert-Exit 'plugin Skip prompt install exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','2','','') }
    Assert-True 'plugin Skip does not install plugin' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\main.dll')))
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'plugin Skip appears in summary' ($out.Contains('  mpv plugin          Skip'))
    Assert-True 'declined plugin omits F12 guidance' (-not $out.Contains('In mpv: F12 opens TuiTube.'))
}

function Test-PromptLauncherDeclinedFresh {
    $case = Setup-Case 'prompt-launcher-no'
    # Answers: menu=Enter, plugin=Enter, launcher=2 (No), proceed=Enter.
    Assert-Exit 'launcher No prompt install exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','','2','') }
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True 'launcher No skips Start Menu shortcut' (-not (Test-Path -LiteralPath $launcherLnk))
    Assert-True 'app still installs when launcher declined' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -PathType Leaf)
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'declined launcher appears in summary' ($out.Contains('  Start Menu shortcut No'))
    $result = ($out -csplit '\[success\]', 2)[-1]
    Assert-True 'declined launcher is not advertised in result block' (-not $result.Contains('  Start Menu shortcut '))
    $manifest = Get-Manifest $case
    Assert-True 'fresh declined launcher manifest is unmanaged' ($manifest.launcher_managed -eq $false)
}

function Test-PromptCancelProceedNoChanges {
    $case = Setup-Case 'prompt-cancel'
    # Answers: menu=Enter, plugin=Enter, launcher=Enter, proceed=2 (cancel).
    Assert-Exit 'cancel at proceed exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','','','2') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'cancel prints cancellation line' ($out -like '*Installation cancelled; nothing was changed.*')
    Assert-True 'cancel does not report app success' (-not ($out.Contains('[success]')))
    Assert-True 'cancel makes no app install' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube')))
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True 'cancel makes no Start Menu shortcut' (-not (Test-Path -LiteralPath $launcherLnk))
    Assert-True 'cancel creates no temp dir in test root' (-not (Test-Path -LiteralPath (Join-Path $case 'root\tmp')))
}

function Test-PromptYesSkipsPrompts {
    $case = Setup-Case 'prompt-yes'
    Assert-Exit '-Yes install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-Yes') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True '-Yes skips prompts' (-not $out.Contains('Choose [1-'))
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True '-Yes still creates launcher' (Test-Path -LiteralPath $launcherLnk -PathType Leaf)
    Assert-True '-Yes does not install plugin' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\main.dll')))
}

function Test-PromptInvalidThenValid {
    $case = Setup-Case 'prompt-invalid'
    # Answers: menu=bogus then Enter (default), plugin=Enter, launcher=Enter, proceed=Enter.
    Assert-Exit 'invalid then valid prompt install exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('bogus','','','','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'invalid input reprints guidance' ($out -like '*Enter a number from 1 to 3 (or q to cancel).*')
    Assert-True 'invalid then valid installs app' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -PathType Leaf)
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True 'invalid then valid launcher uses default' (Test-Path -LiteralPath $launcherLnk -PathType Leaf)
    Assert-True 'invalid then valid installs plugin by default' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\main.dll') -PathType Leaf)
}

function Test-MenuNumericBounds {
    foreach ($invalid in @('999999999999999999999999999999999999', '2147483648', '2147483647', '0', '4')) {
        $case = Setup-Case ('numeric-' + $invalid)
        Assert-Exit 'numeric boundary reprompts then cancels' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @($invalid,'q') }
        $out = [IO.File]::ReadAllText($script:LastOut)
        Assert-True 'numeric boundary shows guidance' ($out.Contains('Enter a number from 1 to 3'))
        Assert-True 'numeric boundary leaves app absent' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe')))
    }
}

function Add-DenoManagers([string]$CaseDir, [string]$Result = 'success') {
    $bin = Join-Path $CaseDir 'fakebin'
    Remove-Item -LiteralPath (Join-Path $bin 'deno.cmd')
    $action = switch ($Result) {
        'failure' { 'exit /b 1' }
        'stale' { 'exit /b 0' }
        'success' { 'echo @exit /b 0 > "%~dp0deno.cmd"' }
    }
    foreach ($manager in 'winget','scoop') {
        $lines = @(
            '@echo off'
            "echo $manager %*>>`"$CaseDir\packages.log`""
            "if not exist `"$CaseDir\root\AppData\Local\TuiTube\.tuitube-install.json`" exit /b 1"
            $action
            'exit /b 0'
        )
        Write-Executable (Join-Path $bin "$manager.cmd") (($lines -join "`r`n") + "`r`n")
    }
}

function Test-DenoConsent {
    $case = Setup-Case 'deno-present'
    Copy-Item (Join-Path $case 'fakebin\deno.cmd') (Join-Path $case 'fakebin\winget.cmd')
    Assert-Exit 'present Deno is left alone' 0 { Invoke-Installer @('-InstallDeno','-Yes') }
    Assert-True 'Deno presence reported' ([IO.File]::ReadAllText($script:LastOut).Contains('Deno found on PATH'))
    Assert-True 'neither Deno nor manager executed' (-not (Test-Path (Join-Path $case 'root\deno-ran')))

    $case = Setup-Case 'deno-default'
    Add-DenoManagers $case
    Assert-Exit 'Deno requires confirmation' 2 { Invoke-Installer @('-InstallDeno') }
    foreach ($flag in '-Update','-Uninstall','-NoYtdlp') {
        Assert-Exit "Deno rejects $flag even in dry runs" 2 { Invoke-Installer @('-InstallDeno','-Yes','-DryRun',$flag) }
    }
    Assert-Exit 'Deno preview' 0 { Invoke-Installer @('-InstallDeno','-Yes','-DryRun') }
    Assert-True 'preview names winget' ([IO.File]::ReadAllText($script:LastOut).Contains('would install Deno with winget'))
    Assert-True 'preview leaves app absent' ($null -eq (Get-Manifest $case))
    $version = @('-Version','v0.1.0-test')
    foreach ($answers in @(@('1','2','q'), @('1','2'), @('1','2','1','1','2'))) {
        Assert-Exit 'cancel, EOF or refusal exits cleanly' 0 { Invoke-InstallerPrompt $version $answers }
        Assert-True 'cancelled before app install' ($null -eq (Get-Manifest $case))
        Assert-True 'Deno prompt reached' ([IO.File]::ReadAllText($script:LastOut).Contains('Deno helps yt-dlp'))
    }
    Assert-Exit 'option 2 skips Deno' 0 { Invoke-InstallerPrompt $version @('1','2','2','1','1') }
    Assert-True 'summary skips Deno' ([IO.File]::ReadAllText($script:LastOut) -match 'Deno +Skip')
    Assert-True 'skipping gives manual setup' ([IO.File]::ReadAllText($script:LastErr).Contains('https://docs.deno.com/'))
    Assert-Exit 'Yes alone skips Deno' 0 { Invoke-Installer @('-Yes') }
    Assert-Exit 'redirected output skips Deno' 0 { Invoke-InstallerRaw $version }
    Assert-Exit 'update skips Deno' 0 { Invoke-Installer @('-Update') }
    Assert-Exit 'menu uninstall skips Deno' 0 { Invoke-InstallerPrompt $version @('3') }
    Assert-True 'no Deno package calls without consent' (-not (Test-Path (Join-Path $case 'packages.log')))
}

function Test-DenoInstall {
    $case = Setup-Case 'deno-install'
    Add-DenoManagers $case
    Add-FakeYtdlp $case
    $log = Join-Path $case 'packages.log'
    $deno = Join-Path $case 'fakebin\deno.cmd'
    Remove-Item -LiteralPath (Join-Path $case 'fakebin\ffmpeg.cmd')
    # Install, skip plugin and FFmpeg, install Deno, accept shortcut and proceed.
    Assert-Exit 'Enter installs Deno with external yt-dlp' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('1','2','2','','1','1') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'summary discloses Deno manager and elevation' ($out -match 'Deno.*winget.*elevation')
    Assert-True 'summary explains Deno ownership' ($out.Contains('managed separately'))
    Assert-True 'detect newly installed Deno' ($out.Contains('Deno found on PATH'))
    Assert-Equal 'one winget invocation' 'winget install --id DenoLand.Deno --exact --silent --accept-package-agreements --accept-source-agreements' ((Get-Content -LiteralPath $log) -join '|')
    Remove-Item -LiteralPath $deno,$log,(Join-Path $case 'fakebin\winget.cmd')
    Assert-Exit 'same-version Scoop repair' 0 { Invoke-Installer @('-InstallDeno','-Yes') }
    Assert-True 'repair skips app replacement' ([IO.File]::ReadAllText($script:LastOut).Contains('app files were not changed'))
    Assert-Equal 'one scoop invocation' 'scoop install deno' ((Get-Content -LiteralPath $log) -join '|')
    Assert-Exit 'uninstall after Deno install' 0 { Invoke-Installer @('-Uninstall') }
    Assert-True 'external Deno survives' (Test-Path -LiteralPath $deno)
}

function Test-DenoWarnings {
    foreach ($reason in 'unsupported','failure','stale') {
        $case = Setup-Case "deno-$reason"
        if ($reason -eq 'unsupported') {
            Remove-Item -LiteralPath (Join-Path $case 'fakebin\deno.cmd')
        } else {
            Add-DenoManagers $case $reason
        }
        Assert-Exit "Deno $reason preserves app result" 0 { Invoke-Installer @('-InstallDeno','-Yes') }
        $out = [IO.File]::ReadAllText($script:LastOut)
        $err = [IO.File]::ReadAllText($script:LastErr)
        Assert-Equal 'one app success' '1' ([regex]::Matches($out, '\[success\]').Count)
        Assert-True 'no false Deno success' (-not $out.Contains('Deno found on PATH'))
        Assert-True "Deno $reason manual recovery" ($err.Contains('https://docs.deno.com/'))
        if ($reason -ne 'unsupported') {
            $calls = @(Get-Content -LiteralPath (Join-Path $case 'packages.log'))
            Assert-True 'no second manager attempt' ($calls.Count -eq 1 -and $calls[0] -like 'winget *')
        }
        if ($reason -eq 'stale') { Assert-True 'stale PATH advice' ($err.Contains('restart mpv')) }
    }
}

function Test-FfmpegPromptDefaultYes {
    $case = Setup-Case 'ffmpeg-default'
    Remove-Item -LiteralPath (Join-Path $case 'fakebin\ffmpeg.cmd') -Force -ErrorAction SilentlyContinue
    [IO.File]::WriteAllText((Join-Path $case 'fakebin\winget.cmd'), "@echo off`r`necho %*>>`"$case\winget.log`"`r`nexit /b 0`r`n")
    # Answers: menu=Enter, plugin=Enter, ffmpeg=Enter (Install default), launcher=Enter, proceed=Enter.
    Assert-Exit 'ffmpeg default prompt install exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','','','','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'ffmpeg default prompt shown' ($out -like '*Install ffmpeg to enable higher-quality video downloads?*')
    Assert-True 'summary shows ffmpeg Install row' ($out.Contains('  ffmpeg              Install'))
    Assert-True 'ffmpeg discloses package manager and elevation' ($out.Contains('system package manager (winget); it may request elevation.'))
    Assert-True 'ffmpeg explains separate rollback' ($out.Contains('System package changes are separate from app rollback.'))
    Assert-True 'ffmpeg default invokes package manager' ((Test-Path -LiteralPath (Join-Path $case 'winget.log') -PathType Leaf) -or ((Test-Path -LiteralPath $script:LastOut) -and ([IO.File]::ReadAllText($script:LastOut) -like '*Installing ffmpeg with*')))
}

function Test-FfmpegPromptNo {
    $case = Setup-Case 'ffmpeg-no'
    Remove-Item -LiteralPath (Join-Path $case 'fakebin\ffmpeg.cmd') -Force -ErrorAction SilentlyContinue
    [IO.File]::WriteAllText((Join-Path $case 'fakebin\winget.cmd'), "@echo off`r`necho %*>>`"$case\winget.log`"`r`nexit /b 0`r`n")
    # Answers: menu=Enter, plugin=Enter, ffmpeg=2 (No), launcher=Enter, proceed=Enter.
    Assert-Exit 'ffmpeg No prompt install exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','','2','','') }
    Assert-True 'ffmpeg No skips package manager' (-not (Test-Path -LiteralPath (Join-Path $case 'winget.log')))
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'ffmpeg No shows Skip in summary' ($out.Contains('  ffmpeg              Skip'))
}

function Test-PromptFallbackWithoutInput {
    $case = Setup-Case 'prompt-fallback'
    $missingInput = Join-Path $case 'missing-prompt-input.txt'
    $oldForcePrompt = $env:TUITUBE_TEST_FORCE_PROMPT
    $oldPromptInput = $env:TUITUBE_TEST_PROMPT_INPUT
    $oldNonInteractive = $env:TUITUBE_TEST_NONINTERACTIVE
    try {
        $env:TUITUBE_TEST_NONINTERACTIVE = $null
        $env:TUITUBE_TEST_FORCE_PROMPT = '1'
        $env:TUITUBE_TEST_PROMPT_INPUT = $missingInput
        Assert-Exit 'unreadable forced prompt falls back and exits zero' 0 { Invoke-InstallerRaw @('-Version','v0.1.0-test') }
    } finally {
        $env:TUITUBE_TEST_FORCE_PROMPT = $oldForcePrompt
        $env:TUITUBE_TEST_PROMPT_INPUT = $oldPromptInput
        $env:TUITUBE_TEST_NONINTERACTIVE = $oldNonInteractive
    }
    $err = [IO.File]::ReadAllText($script:LastErr)
    $matches = [regex]::Matches($err, 'Non-interactive input; using recommended defaults\.')
    Assert-Equal 'fallback line printed once' '1' ([string]$matches.Count)
    Assert-True 'fallback install completes' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -PathType Leaf)
}

function Test-PromptReinstallSkipsLauncherQuestion {
    $case = Setup-Case 'prompt-reinstall-launcher'
    Assert-Exit 'seed install for launcher preservation' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True 'seed Start Menu shortcut exists' (Test-Path -LiteralPath $launcherLnk -PathType Leaf)
    # Reinstall with a managed shortcut present: the launcher question must not be
    # asked at all, and the existing entry stays untouched.
    # Answers: menu=Enter, plugin=Enter, proceed=Enter (no launcher question consumes input).
    Assert-Exit 'reinstall prompt exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'reinstall skips launcher question when managed entry exists' (-not $out.Contains('Create a Start Menu shortcut for TuiTube?'))
    Assert-True 'reinstall leaves existing shortcut' (Test-Path -LiteralPath $launcherLnk -PathType Leaf)
    $manifest = Get-Manifest $case
    Assert-True 'reinstall preserves managed ownership' ($manifest.launcher_managed -eq $true)
}

function Test-PromptReinstallManagedPluginNoRow {
    $case = Setup-Case 'prompt-reinstall-managed-plugin'
    Assert-Exit 'seed install with managed plugin' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallPlugin') }
    $pluginDll = Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\main.dll'
    Assert-True 'seed installs plugin' (Test-Path -LiteralPath $pluginDll -PathType Leaf)
    # Reinstall with an installer-managed plugin present: the plugin question must
    # not be asked, and the summary must omit the plugin row entirely (a 'Skip'
    # row would be misleading since the plugin stays installed).
    # Answers: menu=Enter, proceed=Enter (plugin and launcher questions suppressed).
    Assert-Exit 'managed-plugin reinstall prompt exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'reinstall skips plugin question when plugin already managed' (-not $out.Contains('mpv was found. Install the TuiTube plugin to browse YouTube inside mpv?'))
    Assert-True 'reinstall explains managed plugin' ($out.Contains('The TuiTube mpv plugin is already managed; keeping it installed.'))
    Assert-True 'summary omits plugin row when plugin already managed' (-not $out.Contains('mpv plugin          '))
    Assert-True 'plugin still installed after reinstall' (Test-Path -LiteralPath $pluginDll -PathType Leaf)
    $manifest = Get-Manifest $case
    Assert-True 'reinstall preserves plugin ownership' ($manifest.plugin_managed -eq $true)
}

# Install with a scrubbed PATH (no yt-dlp on PATH) so the bundled yt-dlp.exe is
# installed as TuiTube-managed, then stage the yt-dlp download fixture the
# interactive update flow needs when consent is given.
function Initialize-ManagedYtdlpCase([string]$CaseDir) {
    $oldPath = $env:PATH
    $env:PATH = Get-ScrubbedPath $CaseDir ''
    try {
        Assert-Exit 'seed managed install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    } finally {
        $env:PATH = $oldPath
    }
    $manifest = Get-Manifest $CaseDir
    Assert-True 'seed manifest marks yt-dlp managed' ($manifest.ytdlp_managed -eq $true)
    $exe = Join-Path $CaseDir 'ytdlp\yt-dlp.exe'
    [IO.File]::WriteAllText($exe, 'fixture ytdlp new')
    $hash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText((Join-Path $CaseDir 'ytdlp\SHA2-256SUMS'), "$hash  yt-dlp.exe`n")
}

function Test-UpdatePromptFlow {
    $case = Setup-Case 'update-prompt'
    Initialize-ManagedYtdlpCase $case
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    # Interactive update: only yt-dlp + proceed questions, no upsell prompts.
    # Answers: yt-dlp=Enter (Yes), proceed=Enter.
    Assert-Exit 'interactive update exits zero' 0 { Invoke-InstallerPrompt @('-Update','-Version','v0.2.0-test') @('','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'update flag skips operation menu' (-not $out.Contains('Choose your operation:'))
    Assert-True 'update never suggests installing additional packages' (
        -not ($out -like '*install ffmpeg*') -and
        -not ($out -like '*Install the TuiTube plugin*') -and
        -not ($out -like '*Create a Start Menu shortcut for TuiTube?*'))
    $questionCount = [regex]::Matches($out, 'Choose \[1-').Count
    Assert-Equal 'update asks exactly two questions' '2' ([string]$questionCount)
    Assert-True 'update asks yt-dlp question' ($out -like '*Update TuiTube-managed yt-dlp?*')
    Assert-True 'update prints update summary' ($out.Contains('Update summary:'))
    Assert-True 'update summary shows operation row' ($out.Contains('  Operation           Update'))
    Assert-True 'update asks proceed-with-update question' ($out.Contains('Proceed with update?'))
    Assert-True 'update does not reuse installation wording' (-not $out.Contains('Proceed with installation?'))
    $manifest = Get-Manifest $case
    Assert-True 'update applied new version' ([string]$manifest.version -like '*0.2.0-test*')
    Assert-Equal 'update prints one truthful result' '1' ([string]([regex]::Matches($out, '\[success\] TuiTube updated successfully: v0.1.0-test -> v0.2.0-test\.').Count))
}

function Test-UpdatePromptYtdlpDecline {
    $case = Setup-Case 'update-prompt-no'
    Initialize-ManagedYtdlpCase $case
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    # Answers: yt-dlp=2 (No), proceed=Enter.
    Assert-Exit 'update decline yt-dlp exits zero' 0 { Invoke-InstallerPrompt @('-Update','-Version','v0.2.0-test') @('2','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'declined yt-dlp shows Skip in summary' ($out.Contains('  yt-dlp              Skip'))
    Assert-True 'declined yt-dlp keeps old binary' ([IO.File]::ReadAllText((Join-Path $case 'root\AppData\Local\TuiTube\yt-dlp.exe')) -eq 'fixture ytdlp')
}

function Test-UpdatePromptManagedPlugin {
    $case = Setup-Case 'update-prompt-managed-plugin'
    Add-FakeYtdlp $case
    Assert-Exit 'seed install with managed plugin for update' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallPlugin') }
    $pluginDll = Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\main.dll'
    $ownedPaths = (Get-Manifest $case).plugin_paths -join '|'
    $ownedRuntime = (Get-Manifest $case).managed_runtime_dlls -join '|'
    New-Release 'v0.2.0-test' (Join-Path $case 'release') @{ 'tuitube.dll' = 'updated plugin' }

    Assert-Exit 'declining plugin refresh still updates the app' 0 { Invoke-InstallerPrompt @('-Update','-Version','v0.2.0-test') @('2','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'update asks about refreshing the managed plugin' ($out.Contains('Update the TuiTube-managed mpv plugin?'))
    Assert-True 'plugin refresh recommends option 1' ($out.Contains('  1) Yes (recommended)'))
    Assert-True 'declined plugin refresh shows Skip in summary' ($out.Contains('  mpv plugin          Skip'))
    $manifest = Get-Manifest $case
    Assert-Equal 'update applied the new app version' 'v0.2.0-test' $manifest.version
    Assert-True 'declining plugin refresh retains ownership' ($manifest.plugin_managed -eq $true)
    Assert-Equal 'declining plugin refresh retains owned paths' $ownedPaths ($manifest.plugin_paths -join '|')
    Assert-Equal 'declining plugin refresh retains runtime ownership' $ownedRuntime ($manifest.managed_runtime_dlls -join '|')
    Assert-Equal 'declining plugin refresh keeps the previous plugin' 'fixture dll' ([IO.File]::ReadAllText($pluginDll))

    Assert-Exit 'accepting the default refreshes the stale plugin' 0 { Invoke-InstallerPrompt @('-Update','-Version','v0.2.0-test') @('','') }
    Assert-Equal 'same-version update repairs the mpv scripts copy' 'updated plugin' ([IO.File]::ReadAllText($pluginDll))
}

function Test-UpdateMenuOperation {
    $case = Setup-Case 'update-menu'
    Initialize-ManagedYtdlpCase $case
    Add-DenoManagers $case
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    # Interactive run with no mode flag: pick Update from the operation menu.
    # Answers: menu=2 (Update), yt-dlp=Enter (Yes), proceed=Enter.
    Assert-Exit 'menu-driven update exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.2.0-test') @('2','','') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'menu update shows update summary' ($out.Contains('Update summary:'))
    Assert-True 'menu update skips Deno' (-not $out.Contains('Deno') -and -not (Test-Path (Join-Path $case 'packages.log')))
    Assert-True 'menu update never upsells packages' (
        -not ($out -like '*install ffmpeg*') -and
        -not ($out -like '*Install the TuiTube plugin*'))
    $manifest = Get-Manifest $case
    Assert-True 'menu update applied new version' ([string]$manifest.version -like '*0.2.0-test*')
}

function Test-MenuUninstallOperation {
    $case = Setup-Case 'menu-uninstall'
    Assert-Exit 'seed install for menu uninstall' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    # Interactive run with no mode flag: pick Uninstall from the operation menu.
    # Only one question (the menu) is consumed; uninstall never re-prompts.
    Assert-Exit 'menu-driven uninstall exits zero' 0 { Invoke-InstallerPrompt @('-Version','v0.1.0-test') @('3') }
    Assert-True 'menu uninstall removes app directory' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube')))
    Assert-True 'menu uninstall removes PATH shim' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\bin\tuitube.cmd')))
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True 'menu uninstall removes managed shortcut' (-not (Test-Path -LiteralPath $launcherLnk))
    $out = [IO.File]::ReadAllText($script:LastOut)
    $questionCount = [regex]::Matches($out, 'Choose \[1-').Count
    Assert-Equal 'menu uninstall asks exactly one question' '1' ([string]$questionCount)
    Assert-True 'menu uninstall never shows proceed confirmation' (
        -not $out.Contains('Proceed with installation?') -and
        -not $out.Contains('Proceed with update?'))
}

function Test-ChecksumMismatch {
    $case = Setup-Case 'checksum'
    Assert-Exit 'seed install' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $shaBefore = (Get-FileHash -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -Algorithm SHA256).Hash
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    [IO.File]::WriteAllText((Join-Path $case 'release\SHA256SUMS.txt'), ('0' * 64) + '  tuitube-windows-x64-bundled.zip' + "`n")
    Assert-Exit 'checksum mismatch exits 6' 6 { Invoke-Installer @('-Version','v0.2.0-test') }
    $shaAfter = (Get-FileHash -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -Algorithm SHA256).Hash
    Assert-Equal 'checksum mismatch preserves app' $shaBefore $shaAfter
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'checksum failure does not report success' (-not $out.Contains('[success]'))
}

function Test-Sha256FallbackWithoutGetFileHash {
    # Simulates PowerShell installs lacking Get-FileHash (pre-4.0): the .NET
    # fallback must verify checksums correctly, both accepting valid sums and
    # rejecting corrupted ones.
    $case = Setup-Case 'sha-fallback'
    $old = $env:TUITUBE_TEST_NO_GETFILEHASH
    try {
        $env:TUITUBE_TEST_NO_GETFILEHASH = '1'
        Assert-Exit 'fallback install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
        Assert-True 'fallback install places app' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe'))
        New-Release 'v0.2.0-test' (Join-Path $case 'release')
        [IO.File]::WriteAllText((Join-Path $case 'release\SHA256SUMS.txt'), ('0' * 64) + '  tuitube-windows-x64-bundled.zip' + "`n")
        Assert-Exit 'fallback mismatch still exits 6' 6 { Invoke-Installer @('-Version','v0.2.0-test') }
    } finally {
        $env:TUITUBE_TEST_NO_GETFILEHASH = $old
    }
}

function Test-MissingArchive {
    $case = Setup-Case 'missing-archive'
    Assert-Exit 'seed install' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $shaBefore = (Get-FileHash -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -Algorithm SHA256).Hash
    Remove-Item -LiteralPath (Join-Path $case 'release\tuitube-windows-x64-bundled.zip') -Force
    Assert-Exit 'missing archive exits 5' 5 { Invoke-Installer @('-Version','v0.2.0-test') }
    $shaAfter = (Get-FileHash -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -Algorithm SHA256).Hash
    Assert-Equal 'missing archive preserves app' $shaBefore $shaAfter
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'download failure does not report success' (-not $out.Contains('[success]'))
}

function Test-SmokeRollback {
    $case = Setup-Case 'smoke'
    Assert-Exit 'seed install for rollback' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $shaBefore = (Get-FileHash -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -Algorithm SHA256).Hash
    $fail = Join-Path $case 'fail-smoke.cmd'
    [IO.File]::WriteAllText($fail, "@exit /b 42`r`n")
    $env:TUITUBE_TEST_SMOKE_COMMAND = $fail
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    Assert-Exit 'smoke failure exits 8' 8 { Invoke-Installer @('-Version','v0.2.0-test','-Force') }
    $env:TUITUBE_TEST_SMOKE_COMMAND = $null
    $shaAfter = (Get-FileHash -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -Algorithm SHA256).Hash
    Assert-Equal 'smoke failure restores app' $shaBefore $shaAfter
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'smoke rollback does not report success' (-not $out.Contains('[success]'))
}

function Test-UninstallPreservesData {
    $case = Setup-Case 'uninstall'
    Assert-Exit 'install before uninstall' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $config = Join-Path $case 'root\AppData\Roaming\tuitube'
    New-Item -ItemType Directory -Path $config -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $config 'tuitube.json'), '{"user":true}')
    [IO.File]::WriteAllText((Join-Path $config 'favlist.json'), 'fav')
    [IO.File]::WriteAllText((Join-Path $config 'history.json'), 'hist')
    [IO.File]::WriteAllText((Join-Path $config 'history.sqlite3'), 'database')
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    Assert-Exit 'upgrade exits zero' 0 { Invoke-Installer @('-Version','v0.2.0-test') }
    Assert-Equal 'upgrade preserves legacy history' 'hist' ([IO.File]::ReadAllText((Join-Path $config 'history.json')))
    Assert-Equal 'upgrade preserves SQLite history' 'database' ([IO.File]::ReadAllText((Join-Path $config 'history.sqlite3')))
    Assert-Exit 'uninstall exits zero' 0 { Invoke-Installer @('-Uninstall') }
    Assert-True 'app directory removed' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube')))
    Assert-True 'shim removed' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\bin\tuitube.cmd')))
    $launcherLnk = Join-Path $case 'root\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk'
    Assert-True 'Start Menu shortcut removed on uninstall' (-not (Test-Path -LiteralPath $launcherLnk))
    Assert-True 'managed icon removed on uninstall' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.ico')))
    Assert-Equal 'config preserved' '{"user":true}' ([IO.File]::ReadAllText((Join-Path $config 'tuitube.json')))
    Assert-Equal 'favorites preserved' 'fav' ([IO.File]::ReadAllText((Join-Path $config 'favlist.json')))
    Assert-Equal 'history preserved' 'hist' ([IO.File]::ReadAllText((Join-Path $config 'history.json')))
    Assert-Equal 'SQLite history preserved' 'database' ([IO.File]::ReadAllText((Join-Path $config 'history.sqlite3')))
    $pathRaw = ''
    if (Test-Path -LiteralPath (Join-Path $case 'root\user-path.txt')) {
        $pathRaw = [IO.File]::ReadAllText((Join-Path $case 'root\user-path.txt'))
    }
    Assert-True 'PATH entry removed' (-not ($pathRaw -like '*TuiTube\bin*'))
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'uninstall does not report install success' (-not $out.Contains('[success]'))
}

function Test-ManifestSpecialPaths {
    $case = Setup-Case 'special'
    $special = Join-Path $case ("root\AppData\Local\Tui Tube (spaced) 'single' " + [char]0x00FC)
    Assert-Exit 'special path install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallDir',$special) }
    Assert-True 'special path exe installed' (Test-Path -LiteralPath (Join-Path $special 'tuitube.exe'))
    $out = [IO.File]::ReadAllText($script:LastOut)
    $quotedShim = (Join-Path $special 'bin\tuitube.cmd').Replace("'", "''")
    Assert-True 'completion command escapes embedded single quotes' ($out.Contains("To start now: & '$quotedShim'"))
    $manifestPath = Join-Path $special '.tuitube-install.json'
    $exists = Test-Path -LiteralPath $manifestPath
    Assert-True 'special path manifest exists' $exists
    if ($exists) {
        $m = [IO.File]::ReadAllText($manifestPath, [System.Text.Encoding]::UTF8) | ConvertFrom-Json
        Assert-Equal 'special path preserved in manifest' $special ([string]$m.install_dir)
    } else {
        if ($script:LastOut -and (Test-Path -LiteralPath $script:LastOut)) {
            [IO.File]::ReadAllLines($script:LastOut) | Select-Object -First 40 | ForEach-Object { [Console]::Error.WriteLine("  out: $_") }
        }
        if ($script:LastErr -and (Test-Path -LiteralPath $script:LastErr)) {
            [IO.File]::ReadAllLines($script:LastErr) | Select-Object -First 40 | ForEach-Object { [Console]::Error.WriteLine("  err: $_") }
        }
        $localDir = Join-Path $case 'root\AppData\Local'
        if (Test-Path -LiteralPath $localDir) {
            Get-ChildItem -LiteralPath $localDir -Force | ForEach-Object { [Console]::Error.WriteLine("  dir: $($_.Name)") }
        }
    }
}

function Test-CustomBinDirAndUninstall {
    $case = Setup-Case 'custom-bin'
    $customInstall = Join-Path $case 'root\AppData\Local\Custom TuiTube'
    $customBin = Join-Path $case 'root\AppData\Local\Custom TuiTube Tools\bin'
    Assert-Exit 'custom paths install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallDir',$customInstall,'-BinDir',$customBin) }
    Assert-True 'custom install exe installed' (Test-Path -LiteralPath (Join-Path $customInstall 'tuitube.exe'))
    Assert-True 'custom bin shim installed' (Test-Path -LiteralPath (Join-Path $customBin 'tuitube.cmd'))
    $shimContent = '"' + (Join-Path $customInstall 'tuitube.exe') + '" %*'
    Assert-Equal 'custom bin shim targets install dir' $shimContent ([IO.File]::ReadAllText((Join-Path $customBin 'tuitube.cmd')))
    $pathRaw = [IO.File]::ReadAllText((Join-Path $case 'root\user-path.txt'))
    Assert-True 'custom bin added to PATH' ($pathRaw -like "*$customBin*")
    $manifestPath = Join-Path $customInstall '.tuitube-install.json'
    $manifestExists = Test-Path -LiteralPath $manifestPath
    Assert-True 'custom paths manifest exists' $manifestExists
    if ($manifestExists) {
        $m = [IO.File]::ReadAllText($manifestPath, [System.Text.Encoding]::UTF8) | ConvertFrom-Json
        Assert-Equal 'custom manifest install dir' $customInstall ([string]$m.install_dir)
        Assert-Equal 'custom manifest bin dir' $customBin ([string]$m.bin_dir)
    }
    Assert-Exit 'custom paths uninstall exits zero' 0 { Invoke-Installer @('-Uninstall','-InstallDir',$customInstall) }
    Assert-True 'custom install directory removed' (-not (Test-Path -LiteralPath $customInstall))
    Assert-True 'custom bin shim removed' (-not (Test-Path -LiteralPath (Join-Path $customBin 'tuitube.cmd')))
    $pathAfter = [IO.File]::ReadAllText((Join-Path $case 'root\user-path.txt'))
    Assert-True 'custom bin removed from PATH' (-not ($pathAfter -like "*$customBin*"))
}

function Test-NoYtdlpSlim {
    $case = Setup-Case 'no-ytdlp'
    $script:ArchiveKind = 'slim'
    New-Release 'v0.1.0-test' (Join-Path $case 'release')
    $script:ArchiveKind = 'bundled'
    $releases = @(
        [ordered]@{
            tag_name = 'v0.1.0-test'
            published_at = '2026-01-02T00:00:00Z'
            draft = $false
            assets = @(
                [ordered]@{ name = 'tuitube-windows-x64.zip' },
                [ordered]@{ name = 'SHA256SUMS.txt' }
            )
        }
    )
    ConvertTo-Json -InputObject $releases -Depth 8 | Set-Content -LiteralPath (Join-Path $case 'releases.json') -Encoding UTF8
    $fakeMpv = Join-Path $case 'fakebin\mpv.cmd'
    New-Item -ItemType Directory -Path (Join-Path $case 'fakebin') -Force | Out-Null
    [IO.File]::WriteAllText($fakeMpv, "@exit /b 0`r`n")
    $oldPath = $env:PATH
    $env:PATH = (Join-Path $case 'fakebin') + ';' + $oldPath
    try {
        Add-DenoManagers $case
        Assert-Exit 'no-ytdlp slim install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-NoYtdlp') }
        Assert-True 'no Deno advice' (-not [IO.File]::ReadAllText($script:LastErr).Contains('Deno'))
        Assert-True 'no Deno installation' (-not (Test-Path (Join-Path $case 'packages.log')))
    } finally {
        $env:PATH = $oldPath
    }
    Assert-True 'no-ytdlp does not install yt-dlp' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\yt-dlp.exe')))
}

function Test-UninstallUnmanagedPreserved {
    $case = Setup-Case 'uninstall-unmanaged'
    Assert-Exit 'install before unmanaged preservation' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    [IO.File]::WriteAllText((Join-Path $case 'root\AppData\Local\TuiTube\notes.txt'), 'user file')
    Assert-Exit 'uninstall with unmanaged file exits zero' 0 { Invoke-Installer @('-Uninstall') }
    $preserved = @(Get-ChildItem -LiteralPath (Join-Path $case 'root\AppData\Local') -Directory -Filter 'TuiTube.preserved.*' -ErrorAction SilentlyContinue)
    Assert-True 'unmanaged install moved to preserved directory' ($preserved.Count -eq 1)
    if ($preserved.Count -eq 1) {
        Assert-Equal 'unmanaged file survives uninstall' 'user file' ([IO.File]::ReadAllText((Join-Path $preserved[0].FullName 'notes.txt')))
    }
}

function Test-ManifestMissingRefusesUninstall {
    $case = Setup-Case 'missing-manifest'
    Assert-Exit 'install for missing-manifest test' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    Remove-Item -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\.tuitube-install.json') -Force
    Assert-Exit 'uninstall without manifest exits 9' 9 { Invoke-Installer @('-Uninstall') }
    Assert-True 'uninstall without manifest preserves app' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe'))
}

function Test-UninstallDryRunNoWrite {
    $case = Setup-Case 'uninstall-dry-run'
    Assert-Exit 'install before uninstall dry-run' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $before = @(Get-ChildItem -LiteralPath (Join-Path $case 'root') -Recurse -Force | Select-Object -ExpandProperty FullName | Sort-Object)
    Assert-Exit 'uninstall dry-run exits zero' 0 { Invoke-Installer @('-Uninstall','-DryRun') }
    $after = @(Get-ChildItem -LiteralPath (Join-Path $case 'root') -Recurse -Force | Select-Object -ExpandProperty FullName | Sort-Object)
    Assert-Equal 'uninstall dry-run leaves test root unchanged' ($before -join '|') ($after -join '|')
}

function Test-CorruptManifestRefusesUninstall {
    $case = Setup-Case 'corrupt-manifest'
    Assert-Exit 'install for corrupt-manifest test' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    [IO.File]::WriteAllText((Join-Path $case 'root\AppData\Local\TuiTube\.tuitube-install.json'), '{not json')
    Assert-Exit 'uninstall with corrupt manifest exits 9' 9 { Invoke-Installer @('-Uninstall') }
    Assert-True 'corrupt manifest preserves app' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe'))
}

function Test-ReinstallPreservesYtdlpOwnership {
    $case = Setup-Case 'reinstall-ytdlp'
    $oldPath = $env:PATH
    $emptyBin = Join-Path $case 'emptybin'
    New-Item -ItemType Directory -Path $emptyBin -Force | Out-Null
    $env:PATH = Get-ScrubbedPath $case $emptyBin
    try {
        Assert-Exit 'initial install for ownership test' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
        $manifestBefore = Get-Manifest $case
        Assert-True 'initial manifest marks yt-dlp managed' ($manifestBefore.ytdlp_managed -eq $true)
        Assert-Exit 'same-version reinstall exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
        $manifestAfter = Get-Manifest $case
        Assert-True 'same-version reinstall preserves yt-dlp ownership' ($manifestAfter.ytdlp_managed -eq $true)
        Assert-True 'same-version reinstall preserves yt-dlp path' ([string]$manifestAfter.ytdlp_path -like '*yt-dlp.exe')
    } finally {
        $env:PATH = $oldPath
    }
}

function Test-SameVersionRepairsStaleBinary {
    $case = Setup-Case 'stale-same-version'
    Assert-Exit 'seed install for stale repair' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $exe = Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe'
    [IO.File]::WriteAllText($exe, 'stale exe', (New-Object System.Text.UTF8Encoding($false)))
    New-AppProbe $case 'stale-installed' | Out-Null
    Assert-Exit 'same-version stale binary repairs' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $out = [IO.File]::ReadAllText($script:LastOut)
    Assert-True 'stale repair reports reinstall' ($out -like '*reinstalling v0.1.0-test*')
    Assert-Equal 'stale repair installs expected binary' 'fixture exe' ([IO.File]::ReadAllText($exe))
}

function Test-StagedVersionMismatch {
    $case = Setup-Case 'staged-version-mismatch'
    New-AppProbe $case 'stale-staged' | Out-Null
    Assert-Exit 'staged version mismatch exits 8' 8 { Invoke-Installer @('-Version','v0.1.0-test') }
    Assert-True 'staged version mismatch installs nothing' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe')))
}

function Test-LegacyBinaryCompatibility {
    $case = Setup-Case 'legacy-binary'
    New-AppProbe $case 'legacy' | Out-Null
    Assert-Exit 'legacy binary install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    Assert-True 'legacy binary accepted' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -PathType Leaf)
}

function Test-IncompatibleBinaryRejected {
    $case = Setup-Case 'incompatible-binary'
    New-AppProbe $case 'incompatible' | Out-Null
    Assert-Exit 'incompatible binary exits 8' 8 { Invoke-Installer @('-Version','v0.1.0-test') }
    Assert-True 'incompatible binary installs nothing' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe')))
}

function Test-UpdateDoesNotInvokePackageManager {
    $case = Setup-Case 'update-no-pm'
    $fakeBin = Join-Path $case 'fakebin'
    New-Item -ItemType Directory -Path $fakeBin -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $fakeBin 'winget.cmd'), "@echo off`r`necho %*>>`"$case\winget.log`"`r`nexit /b 0`r`n")
    [IO.File]::WriteAllText((Join-Path $fakeBin 'scoop.cmd'), "@echo off`r`necho %*>>`"$case\scoop.log`"`r`nexit /b 0`r`n")
    $oldPath = $env:PATH
    $env:PATH = $fakeBin + ';' + $oldPath
    try {
        Assert-Exit 'seed install for update no-pm' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
        Assert-Exit 'update does not invoke package manager' 0 { Invoke-Installer @('-Update','-Version','v0.1.0-test') }
    } finally {
        $env:PATH = $oldPath
    }
    Assert-True 'update made no winget call' (-not (Test-Path -LiteralPath (Join-Path $case 'winget.log')))
    Assert-True 'update made no scoop call' (-not (Test-Path -LiteralPath (Join-Path $case 'scoop.log')))
}

function Test-UpdateRejectsInstallFlags {
    Setup-Case 'update-flags' | Out-Null
    Assert-Exit 'update with install-ffmpeg exits 2' 2 { Invoke-Installer @('-Update','-InstallFfmpeg','-Yes') }
    Assert-Exit 'update with no-ytdlp exits 2' 2 { Invoke-Installer @('-Update','-NoYtdlp') }
}

function Add-FakeYtdlp([string]$CaseDir) {
    $fakeBin = Join-Path $CaseDir 'fakebin'
    New-Item -ItemType Directory -Path $fakeBin -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $fakeBin 'yt-dlp.cmd'), "@exit /b 0`r`n")
}

function Get-ScrubbedPath([string]$CaseDir, [string]$PrefixDir) {
    $systemRoot = $env:SystemRoot
    if ([string]::IsNullOrEmpty($systemRoot)) { $systemRoot = 'C:\Windows' }
    $kept = @(
        (Join-Path $systemRoot 'system32'),
        $systemRoot,
        (Join-Path $systemRoot 'System32\WindowsPowerShell\v1.0')
    )
    $parts = @()
    $caseFakeBin = Join-Path $CaseDir 'fakebin'
    if (Test-Path -LiteralPath $caseFakeBin -PathType Container) { $parts += $caseFakeBin }
    if (-not [string]::IsNullOrEmpty($PrefixDir)) { $parts += $PrefixDir }
    $parts += $kept
    return ($parts -join ';')
}

function Test-PathYtdlpReusedNotDuplicated {
    $case = Setup-Case 'path-ytdlp-reuse'
    Add-FakeYtdlp $case
    $oldPath = $env:PATH
    $env:PATH = Get-ScrubbedPath $case (Join-Path $case 'fakebin')
    try {
        Assert-Exit 'install with PATH yt-dlp exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    } finally {
        $env:PATH = $oldPath
    }
    Assert-True 'app exe installed despite PATH yt-dlp reuse' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe'))
    Assert-True 'no duplicate yt-dlp.exe in install dir' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\yt-dlp.exe')))
    Assert-True 'bundled mpv.exe still installed' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\mpv.exe'))
    $manifest = Get-Manifest $case
    Assert-True 'manifest marks yt-dlp unmanaged for PATH reuse' ($manifest.ytdlp_managed -eq $false)
    Assert-True 'manifest records PATH yt-dlp location' ([string]$manifest.ytdlp_path -like '*yt-dlp*')
    Assert-True 'managed files exclude yt-dlp.exe' (-not (@($manifest.managed_files) -contains 'yt-dlp.exe'))
}

function Test-NoPathYtdlpKeepsManagedBehavior {
    $case = Setup-Case 'no-path-ytdlp'
    $oldPath = $env:PATH
    $emptyBin = Join-Path $case 'emptybin'
    New-Item -ItemType Directory -Path $emptyBin -Force | Out-Null
    $env:PATH = Get-ScrubbedPath $case $emptyBin
    try {
        Assert-Exit 'install without PATH yt-dlp exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    } finally {
        $env:PATH = $oldPath
    }
    Assert-True 'bundled yt-dlp.exe installed when no PATH copy' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\yt-dlp.exe'))
    $manifest = Get-Manifest $case
    Assert-True 'manifest marks yt-dlp managed without PATH copy' ($manifest.ytdlp_managed -eq $true)
}

function Test-ManagedUpgradeKeepsManagedWithPathYtdlp {
    $case = Setup-Case 'managed-upgrade-ytdlp'
    $seedBin = Join-Path $case 'seedbin'
    New-Item -ItemType Directory -Path $seedBin -Force | Out-Null
    $oldSeedPath = $env:PATH
    $env:PATH = Get-ScrubbedPath $case $seedBin
    try {
        Assert-Exit 'seed managed install' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    } finally {
        $env:PATH = $oldSeedPath
    }
    $manifestSeed = Get-Manifest $case
    Assert-True 'seed manifest marks yt-dlp managed' ($manifestSeed.ytdlp_managed -eq $true)
    Add-FakeYtdlp $case
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    $releases = @(
        [ordered]@{
            tag_name = 'v0.2.0-test'
            published_at = '2026-01-03T00:00:00Z'
            draft = $false
            assets = @(
                [ordered]@{ name = 'tuitube-windows-x64-bundled.zip' },
                [ordered]@{ name = 'SHA256SUMS.txt' }
            )
        }
    )
    ConvertTo-Json -InputObject $releases -Depth 8 | Set-Content -LiteralPath (Join-Path $case 'releases.json') -Encoding UTF8
    $oldPath = $env:PATH
    $env:PATH = Get-ScrubbedPath $case (Join-Path $case 'fakebin')
    try {
        Assert-Exit 'upgrade with PATH yt-dlp exits zero' 0 { Invoke-Installer @('-Version','v0.2.0-test') }
    } finally {
        $env:PATH = $oldPath
    }
    Assert-True 'managed yt-dlp.exe still present after upgrade' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\yt-dlp.exe'))
    $manifest = Get-Manifest $case
    Assert-True 'managed upgrade keeps yt-dlp managed despite PATH copy' ($manifest.ytdlp_managed -eq $true)
}

function Test-PostSwapSmokeRollback {
    $case = Setup-Case 'post-swap'
    Assert-Exit 'seed install for post-swap rollback' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $shaBefore = (Get-FileHash -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -Algorithm SHA256).Hash
    $pathBefore = ''
    if (Test-Path -LiteralPath (Join-Path $case 'root\user-path.txt')) {
        $pathBefore = [IO.File]::ReadAllText((Join-Path $case 'root\user-path.txt'))
    }
    $fail = Join-Path $case 'fail-installed-smoke.cmd'
    [IO.File]::WriteAllText($fail, "@exit /b 42`r`n")
    $env:TUITUBE_TEST_SMOKE_COMMAND = $fail
    $env:TUITUBE_TEST_SMOKE_INSTALLED_ONLY = '1'
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    Assert-Exit 'post-swap smoke failure exits 8' 8 { Invoke-Installer @('-Version','v0.2.0-test','-Force') }
    $env:TUITUBE_TEST_SMOKE_COMMAND = $null
    $env:TUITUBE_TEST_SMOKE_INSTALLED_ONLY = $null
    $shaAfter = (Get-FileHash -LiteralPath (Join-Path $case 'root\AppData\Local\TuiTube\tuitube.exe') -Algorithm SHA256).Hash
    Assert-Equal 'post-swap smoke failure restores app' $shaBefore $shaAfter
    $manifest = Get-Manifest $case
    Assert-Equal 'post-swap smoke failure restores manifest version' 'v0.1.0-test' ([string]$manifest.version)
    $pathAfter = ''
    if (Test-Path -LiteralPath (Join-Path $case 'root\user-path.txt')) {
        $pathAfter = [IO.File]::ReadAllText((Join-Path $case 'root\user-path.txt'))
    }
    Assert-Equal 'post-swap smoke failure preserves PATH' $pathBefore $pathAfter
}

function Test-DryRunSlimWithoutMpv {
    $case = Setup-Case 'dry-run-slim'
    $script:ArchiveKind = 'slim'
    New-Release 'v0.1.0-test' (Join-Path $case 'release')
    $script:ArchiveKind = 'bundled'
    $oldPath = $env:PATH
    $env:PATH = 'C:\Windows\System32'
    try {
        Assert-Exit 'dry-run slim without mpv exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-NoYtdlp','-DryRun') }
    } finally {
        $env:PATH = $oldPath
    }
}

function Test-UninstallPreservesUnrelatedPathEntry {
    $case = Setup-Case 'unrelated-path'
    $entry = Join-Path $case 'root\AppData\Local\TuiTube\bin'
    [IO.File]::WriteAllText((Join-Path $case 'root\user-path.txt'), $entry + ';C:\Other')
    Assert-Exit 'install with pre-existing PATH entry exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    $manifest = Get-Manifest $case
    Assert-True 'manifest records no PATH addition for pre-existing entry' ($manifest.path_entry_added -eq $false)
    Assert-Exit 'uninstall with pre-existing PATH entry exits zero' 0 { Invoke-Installer @('-Uninstall') }
    $raw = [IO.File]::ReadAllText((Join-Path $case 'root\user-path.txt'))
    Assert-True 'uninstall preserves pre-existing PATH entry' ($raw -like '*TuiTube\bin*')
}

function Add-FakeMpvToPath([string]$CaseDir) {
    $fakeMpv = Join-Path $CaseDir 'fakebin\mpv.cmd'
    New-Item -ItemType Directory -Path (Join-Path $CaseDir 'fakebin') -Force | Out-Null
    [IO.File]::WriteAllText($fakeMpv, "@exit /b 0`r`n")
    $script:MpvOldPath = $env:PATH
    $env:PATH = (Join-Path $CaseDir 'fakebin') + ';' + $env:PATH
}

function Test-PluginInstall {
    $case = Setup-Case 'plugin'
    Add-FakeMpvToPath $case
    $oldPath = $script:MpvOldPath
    try {
        Assert-Exit 'plugin install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallPlugin') }
        Assert-True 'plugin dll installed as main.dll in subdir' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\main.dll'))
        Assert-True 'plugin runtime dll installed in subdir' (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\runtime.dll'))
        Assert-True 'no dlls at scripts root' (@(Get-ChildItem -LiteralPath (Join-Path $case 'root\AppData\Roaming\mpv\scripts') -Filter '*.dll' -File -ErrorAction SilentlyContinue).Count -eq 0)
        $manifest = Get-Manifest $case
        Assert-True 'manifest records plugin ownership' ($manifest.plugin_managed -eq $true)
        Assert-True 'manifest records runtime DLL as relative path' (@($manifest.managed_runtime_dlls) -contains 'tuitube\runtime.dll')
        Assert-Exit 'plugin uninstall exits zero' 0 { Invoke-Installer @('-Uninstall') }
        Assert-True 'managed plugin removed' (-not (Test-Path -LiteralPath (Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube\main.dll')))
    } finally {
        $env:PATH = $oldPath
    }
}

function Test-PluginSubdirLayout {
    $case = Setup-Case 'plugin-subdir-layout'
    New-Release 'v0.1.0-test' (Join-Path $case 'release') @{
        'tuitube-plugin.dll' = 'fixture payload'
        'PLUGIN-DEPS.txt' = "runtime.dll`ntuitube-plugin.dll`n"
    }
    Add-FakeMpvToPath $case
    $oldPath = $script:MpvOldPath
    try {
        Assert-Exit 'subdir layout install exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallPlugin') }
        $scriptsRoot = Join-Path $case 'root\AppData\Roaming\mpv\scripts'
        $subdir = Join-Path $scriptsRoot 'tuitube'
        Assert-True 'main.dll present in tuitube subdir' (Test-Path -LiteralPath (Join-Path $subdir 'main.dll') -PathType Leaf)
        Assert-True 'runtime.dll beside main.dll' (Test-Path -LiteralPath (Join-Path $subdir 'runtime.dll') -PathType Leaf)
        Assert-Equal 'payload beside main.dll' 'fixture payload' ([IO.File]::ReadAllText((Join-Path $subdir 'tuitube-plugin.dll')))
        Assert-True 'main.dll content is the plugin entry point' ([IO.File]::ReadAllText((Join-Path $subdir 'main.dll')) -eq 'fixture dll')
        Assert-True 'zero dll files at scripts root' (@(Get-ChildItem -LiteralPath $scriptsRoot -Filter '*.dll' -File -ErrorAction SilentlyContinue).Count -eq 0)
        Assert-True 'no flat tuitube.dll at scripts root' (-not (Test-Path -LiteralPath (Join-Path $scriptsRoot 'tuitube.dll')))
    } finally {
        $env:PATH = $oldPath
    }
}

function Test-UpgradeCleansFlatLayout {
    $case = Setup-Case 'plugin-upgrade-cleans'
    Add-FakeMpvToPath $case
    $oldPath = $script:MpvOldPath
    try {
        Assert-Exit 'seed install for flat-layout cleanup' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallPlugin') }
        # Simulate a legacy flat-layout install: move the managed plugin files
        # flat into scripts\ and rewrite the manifest to the old format
        # (flat plugin_paths + leaf-name managed_runtime_dlls).
        $scriptsRoot = Join-Path $case 'root\AppData\Roaming\mpv\scripts'
        $subdir = Join-Path $scriptsRoot 'tuitube'
        Move-Item -LiteralPath (Join-Path $subdir 'main.dll') -Destination (Join-Path $scriptsRoot 'tuitube.dll') -Force
        Move-Item -LiteralPath (Join-Path $subdir 'runtime.dll') -Destination (Join-Path $scriptsRoot 'runtime.dll') -Force
        Remove-Item -LiteralPath $subdir -Recurse -Force
        $manifestPath = Join-Path $case 'root\AppData\Local\TuiTube\.tuitube-install.json'
        $manifest = [IO.File]::ReadAllText($manifestPath) | ConvertFrom-Json
        $flatPlugin = Join-Path $scriptsRoot 'tuitube.dll'
        $flatRuntime = Join-Path $scriptsRoot 'runtime.dll'
        $manifest.plugin_paths = @($flatPlugin, $flatRuntime)
        $manifest.managed_runtime_dlls = @('runtime.dll')
        [IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 8), (New-Object System.Text.UTF8Encoding($false)))
        $thirdParty = Join-Path $scriptsRoot 'other.dll'
        $backup = $flatRuntime + '.bak.previous'
        [IO.File]::WriteAllText($thirdParty, 'other plugin')
        [IO.File]::WriteAllText($backup, 'old backup')
        $beforeManifest = [IO.File]::ReadAllText($manifestPath)
        $locked = [IO.File]::Open($flatRuntime, 'Open', 'Read', 'Read')
        try {
            Assert-Exit 'locked legacy runtime fails migration' 9 { Invoke-Installer @('-Update') }
        } finally { $locked.Dispose() }
        $env:TUITUBE_TEST_FAIL_BEFORE_MANIFEST = '1'
        try {
            Assert-Exit 'injected failure rolls back migration' 9 { Invoke-Installer @('-Update') }
        } finally { $env:TUITUBE_TEST_FAIL_BEFORE_MANIFEST = $null }
        Assert-Equal 'migration rollback retains manifest' $beforeManifest ([IO.File]::ReadAllText($manifestPath))
        Assert-Equal 'migration rollback restores flat plugin' 'fixture dll' ([IO.File]::ReadAllText($flatPlugin))
        Assert-Equal 'migration rollback restores flat runtime' 'fixture runtime' ([IO.File]::ReadAllText($flatRuntime))
        # Same-version repair run: must migrate to the subdir layout and remove
        # every legacy flat file so mpv cannot double-load anything.
        Assert-Exit 'same-version update migrates managed plugin' 0 { Invoke-Installer @('-Version','v0.1.0-test','-Update') }
        Assert-True 'flat tuitube.dll removed by migration' (-not (Test-Path -LiteralPath $flatPlugin))
        Assert-True 'flat runtime.dll removed by migration' (-not (Test-Path -LiteralPath $flatRuntime))
        Assert-Equal 'third-party script retained' 'other plugin' ([IO.File]::ReadAllText($thirdParty))
        Assert-Equal 'previous backup retained' 'old backup' ([IO.File]::ReadAllText($backup))
        Assert-True 'subdir main.dll present after migration' (Test-Path -LiteralPath (Join-Path $subdir 'main.dll') -PathType Leaf)
        Assert-True 'subdir runtime.dll present after migration' (Test-Path -LiteralPath (Join-Path $subdir 'runtime.dll') -PathType Leaf)
        New-Release 'v0.2.0-test' (Join-Path $case 'release') @{
            'tuitube.dll' = 'updated plugin'
            'PLUGIN-DEPS.txt' = "new-runtime.dll`n"
            'new-runtime.dll' = 'updated runtime'
            'runtime.dll' = $null
        }
        Assert-Exit 'newer update refreshes managed plugin' 0 { Invoke-Installer @('-Version','v0.2.0-test','-Update') }
        Assert-Equal 'updated plugin bytes' 'updated plugin' ([IO.File]::ReadAllText((Join-Path $subdir 'main.dll')))
        Assert-True 'retired bundle dependency removed' (-not (Test-Path -LiteralPath (Join-Path $subdir 'runtime.dll')))
        Assert-True 'updated manifest owns new dependency' ((Get-Manifest $case).plugin_paths -contains (Join-Path $subdir 'new-runtime.dll'))
        $before = Get-Manifest $case
        $before.PSObject.Properties.Remove('installed_at')
        Assert-Exit 'repeat managed update succeeds' 0 { Invoke-Installer @('-Version','v0.2.0-test','-Update') }
        $after = Get-Manifest $case
        $after.PSObject.Properties.Remove('installed_at')
        Assert-Equal 'repeat managed update preserves ownership' (ConvertTo-Json $before -Depth 8) (ConvertTo-Json $after -Depth 8)


    } finally {
        $env:PATH = $oldPath
    }
}

function Test-PluginInventory {
    $case = Setup-Case 'plugin-inventory'
    $release = Join-Path $case 'release'
    $app = Join-Path $case 'root\AppData\Local\TuiTube'
    $bundle = Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube'
    New-Release 'v0.1.0-test' $release @{ 'PLUGIN-DEPS.txt' = "runtime.dll`nmissing.dll`n" }
    Assert-Exit 'incomplete plugin inventory fails before install' 7 { Invoke-Installer @('-InstallPlugin') }
    Assert-True 'bad inventory installs no app' (-not (Test-Path -LiteralPath $app))
    New-Release 'v0.1.0-test' $release @{ 'PLUGIN-DEPS.txt' = '' }
    Assert-Exit 'empty inventory installs standalone plugin' 0 { Invoke-Installer @('-InstallPlugin') }
    Assert-True 'empty inventory excludes runtime' (-not (Test-Path -LiteralPath (Join-Path $bundle 'runtime.dll')))
    Remove-Item -LiteralPath (Join-Path $app 'tuitube.dll')
    Assert-Exit 'missing local plugin source repaired from archive' 0 { Invoke-Installer @('-Update') }
    Assert-True 'verified source restored' (Test-Path -LiteralPath (Join-Path $app 'tuitube.dll') -PathType Leaf)

    New-Release 'v0.1.0-test' $release @{ 'PLUGIN-DEPS.txt' = $null }
    New-AppProbe $case 'legacy' | Out-Null
    Assert-Exit 'legacy version probe takes verified archive path' 0 { Invoke-Installer @('-Update') }
    Assert-True 'legacy archive DLL fallback installed' (Test-Path -LiteralPath (Join-Path $bundle 'runtime.dll') -PathType Leaf)
}

function Test-AppFileOwnership {
    $case = Setup-Case 'app-file-ownership'
    $app = Join-Path $case 'root\AppData\Local\TuiTube'
    $nested = 'personal\notes.txt'
    Assert-Exit 'unattended install seeds app' 0 { Invoke-Installer @('-Yes') }
    Assert-True 'unattended install leaves plugin off' (-not (Get-Manifest $case).plugin_managed)
    New-Item -ItemType Directory -Path "$app\personal", "$app.bak.previous" | Out-Null
    [IO.File]::WriteAllText((Join-Path $app $nested), 'my notes')
    [IO.File]::WriteAllText("$app.bak.previous\notes.txt", 'old backup')
    Assert-Exit 'same-tag repair succeeds' 0 { Invoke-Installer @('-Update') }
    Assert-True 'same-tag repair leaves notes unmanaged' ((Get-Manifest $case).managed_files -notcontains $nested)
    Assert-Equal 'same-tag repair preserves notes' 'my notes' ([IO.File]::ReadAllText((Join-Path $app $nested)))
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    Assert-Exit 'upgrade keeps user files' 0 { Invoke-Installer @('-Version','v0.2.0-test','-Update') }
    Assert-True 'upgrade leaves notes unmanaged' ((Get-Manifest $case).managed_files -notcontains $nested)
    Assert-Equal 'upgrade preserves notes' 'my notes' ([IO.File]::ReadAllText((Join-Path $app $nested)))
    Assert-Equal 'upgrade preserves old backup' 'old backup' ([IO.File]::ReadAllText("$app.bak.previous\notes.txt"))
    Assert-Exit 'uninstall keeps user files' 0 { Invoke-Installer @('-Uninstall') }
    $preserved = Get-ChildItem -Path "$app.preserved.*" -Directory | Select-Object -First 1
    Assert-Equal 'uninstall preserves notes' 'my notes' ([IO.File]::ReadAllText((Join-Path $preserved.FullName $nested)))
}

function Test-ForceRecovery {
    $case = Setup-Case 'force-recovery'
    $app = Join-Path $case 'root\AppData\Local\TuiTube'
    New-Item -ItemType Directory -Path $app -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $app 'manual.txt'), 'manual copy')
    Assert-Exit 'forced manual replacement succeeds' 0 { Invoke-Installer @('-Force') }
    $backup = Get-ChildItem -Path "$app.bak.*" -Directory | Select-Object -First 1
    Assert-Equal 'forced manual replacement saves old directory' 'manual copy' ([IO.File]::ReadAllText((Join-Path $backup.FullName 'manual.txt')))
    [IO.File]::WriteAllText((Join-Path $app 'new-file.txt'), 'user copy')
    New-Release 'v0.2.0-test' (Join-Path $case 'release') @{ 'new-file.txt' = 'release copy' }
    Assert-Exit 'upgrade refuses unmanaged collision' 9 { Invoke-Installer @('-Version','v0.2.0-test') }
    Assert-Equal 'refused collision leaves user file' 'user copy' ([IO.File]::ReadAllText((Join-Path $app 'new-file.txt')))
    Assert-Exit 'forced collision has recovery path' 0 { Invoke-Installer @('-Version','v0.2.0-test','-Force') }
    $recovery = Get-ChildItem -Path "$app.bak.*" -Directory | Where-Object {
        Test-Path -LiteralPath (Join-Path $_.FullName 'new-file.txt')
    } | Select-Object -First 1
    Assert-Equal 'forced collision saves user file' 'user copy' ([IO.File]::ReadAllText((Join-Path $recovery.FullName 'new-file.txt')))
    Assert-Equal 'forced collision installs release file' 'release copy' ([IO.File]::ReadAllText((Join-Path $app 'new-file.txt')))
}

function Test-RefreshRollback {
    $case = Setup-Case 'refresh-rollback'
    Initialize-ManagedYtdlpCase $case
    $app = Join-Path $case 'root\AppData\Local\TuiTube'
    $manifest = Join-Path $app '.tuitube-install.json'
    $pathFile = Join-Path $case 'root\user-path.txt'
    $beforeManifest = [IO.File]::ReadAllText($manifest)
    $beforePath = [IO.File]::ReadAllText($pathFile)
    $env:TUITUBE_TEST_FAIL_BEFORE_MANIFEST = '1'
    try {
        Assert-Exit 'failed consented refresh rolls back' 9 {
            Invoke-InstallerPrompt @('-Update','-Version','v0.1.0-test') @('','')
        }
    } finally {
        $env:TUITUBE_TEST_FAIL_BEFORE_MANIFEST = $null
    }
    Assert-Equal 'prior manifest restored' $beforeManifest ([IO.File]::ReadAllText($manifest))
    Assert-Equal 'prior PATH restored' $beforePath ([IO.File]::ReadAllText($pathFile))
    Assert-Equal 'prior yt-dlp restored' 'fixture ytdlp' ([IO.File]::ReadAllText((Join-Path $app 'yt-dlp.exe')))
    Assert-Exit 'consented refresh retries' 0 { Invoke-InstallerPrompt @('-Update','-Version','v0.1.0-test') @('','') }
}

function Test-UninstallRemovesEmptySubdir {
    $case = Setup-Case 'plugin-uninstall-subdir'
    Add-FakeMpvToPath $case
    $oldPath = $script:MpvOldPath
    try {
        Assert-Exit 'seed install for subdir removal' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallPlugin') }
        $subdir = Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube'
        Assert-True 'subdir exists before uninstall' (Test-Path -LiteralPath $subdir -PathType Container)
        Assert-Exit 'uninstall exits zero' 0 { Invoke-Installer @('-Uninstall') }
        Assert-True 'empty plugin subdir removed by uninstall' (-not (Test-Path -LiteralPath $subdir))
    } finally {
        $env:PATH = $oldPath
    }
}

function Test-OrphanFlatPluginBackedUp {
    $case = Setup-Case 'plugin-orphan-flat'
    Add-FakeMpvToPath $case
    $oldPath = $script:MpvOldPath
    try {
        # An unmanaged flat tuitube.dll with DIFFERENT content from the staged
        # plugin must never survive as a loadable plugin (mpv would load both
        # copies); it gets renamed aside with a warning instead of deleted.
        $scriptsRoot = Join-Path $case 'root\AppData\Roaming\mpv\scripts'
        New-Item -ItemType Directory -Path $scriptsRoot -Force | Out-Null
        $orphan = Join-Path $scriptsRoot 'tuitube.dll'
        [IO.File]::WriteAllText($orphan, 'orphan plugin with different content')
        Assert-Exit 'install with orphan flat plugin exits zero' 0 { Invoke-Installer @('-Version','v0.1.0-test','-InstallPlugin') }
        Assert-True 'orphan flat plugin no longer loadable' (-not (Test-Path -LiteralPath $orphan))
        Assert-True 'orphan flat plugin preserved as backup' (@(Get-ChildItem -LiteralPath $scriptsRoot -Filter 'tuitube.dll.bak.*' -File -ErrorAction SilentlyContinue).Count -ge 1)
        Assert-True 'subdir main.dll installed despite orphan' (Test-Path -LiteralPath (Join-Path $scriptsRoot 'tuitube\main.dll') -PathType Leaf)
    } finally {
        $env:PATH = $oldPath
    }
}

function Test-PluginConflict {
    $case = Setup-Case 'plugin-conflict'
    $fakeMpv = Join-Path $case 'fakebin\mpv.cmd'
    New-Item -ItemType Directory -Path (Join-Path $case 'fakebin') -Force | Out-Null
    [IO.File]::WriteAllText($fakeMpv, "@exit /b 0`r`n")
    $pluginDir = Join-Path $case 'root\AppData\Roaming\mpv\scripts\tuitube'
    New-Item -ItemType Directory -Path $pluginDir -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $pluginDir 'runtime.dll'), 'different')
    $oldPath = $env:PATH
    $env:PATH = (Join-Path $case 'fakebin') + ';' + $oldPath
    try {
        Assert-Exit 'plugin conflict exits 9' 9 { Invoke-Installer @('-Version','v0.1.0-test','-InstallPlugin') }
        Assert-Equal 'plugin conflict preserves file' 'different' ([IO.File]::ReadAllText((Join-Path $pluginDir 'runtime.dll')))
    } finally {
        $env:PATH = $oldPath
    }
}

function Test-DuplicateChecksum {
    $case = Setup-Case 'duplicate-checksum'
    Assert-Exit 'seed install for duplicate checksum' 0 { Invoke-Installer @('-Version','v0.1.0-test') }
    New-Release 'v0.2.0-test' (Join-Path $case 'release')
    $zip = Join-Path $case 'release\tuitube-windows-x64-bundled.zip'
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText((Join-Path $case 'release\SHA256SUMS.txt'), "$hash  tuitube-windows-x64-bundled.zip`n$hash  tuitube-windows-x64-bundled.zip`n")
    Assert-Exit 'duplicate checksum exits 6' 6 { Invoke-Installer @('-Version','v0.2.0-test') }
}

function Test-ArchiveTraversal {
    $case = Setup-Case 'traversal'
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zipPath = Join-Path $case 'release\tuitube-windows-x64-bundled.zip'
    Remove-Item -LiteralPath $zipPath -Force
    $stream = [IO.File]::Open($zipPath, [IO.FileMode]::CreateNew)
    try {
        $zip = New-Object IO.Compression.ZipArchive($stream, [IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($name in @('tuitube-windows-x64-bundled/tuitube.exe','tuitube-windows-x64-bundled/tuitube.dll','tuitube-windows-x64-bundled/tuitube.json','tuitube-windows-x64-bundled/mpv.exe','tuitube-windows-x64-bundled/yt-dlp.exe','tuitube-windows-x64-bundled/../escape')) {
                $entry = $zip.CreateEntry($name)
                $writer = New-Object IO.StreamWriter($entry.Open())
                try { $writer.Write('x') } finally { $writer.Dispose() }
            }
        } finally { $zip.Dispose() }
    } finally { $stream.Dispose() }
    $hash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText((Join-Path $case 'release\SHA256SUMS.txt'), "$hash  tuitube-windows-x64-bundled.zip`n")
    Assert-Exit 'archive traversal exits 7' 7 { Invoke-Installer @('-Version','v0.1.0-test') }
}

$script:Root = $env:TUITUBE_TEST_ROOT
if ([string]::IsNullOrEmpty($script:Root)) {
    $script:Root = Join-Path ([IO.Path]::GetTempPath()) ('tuitube-ps-test-' + [Guid]::NewGuid().ToString('N'))
}
if (-not (Test-Path -LiteralPath $script:Root)) {
    New-Item -ItemType Directory -Path $script:Root -Force | Out-Null
}

$onWindows = $false
try {
    $onWindows = [System.Runtime.InteropServices.RuntimeInformation]::IsOSPlatform(
        [System.Runtime.InteropServices.OSPlatform]::Windows)
} catch {
    $onWindows = $true
}
if (-not $onWindows -and [string]::IsNullOrEmpty($env:TUITUBE_TEST_ROOT)) {
    [Console]::Out.WriteLine('SKIP: install.ps1 tests require Windows PowerShell; this host is not Windows.')
    exit 0
}
if (-not $onWindows) {
    [Console]::Out.WriteLine('SKIP: install.ps1 tests require Windows; this host is not Windows.')
    exit 0
}

$originalPath = $env:PATH
try {
    [Console]::Out.WriteLine('TAP version 13')
    Test-Help
    Test-DryRunNoWrite
    Test-StableReleaseSelection
    Test-StableAtomFallback
    Test-HappyPath
    Test-UpdateWithoutPriorInstall
    Test-ManifestFailureNoSuccess
    Test-FfmpegFailureKeepsAppSuccess
    Test-PromptDefaultsEnter
    Test-PromptPluginDeclined
    Test-PromptLauncherDeclinedFresh
    Test-PromptCancelProceedNoChanges
    Test-PromptYesSkipsPrompts
    Test-PromptInvalidThenValid
    Test-MenuNumericBounds
    Test-FfmpegPromptDefaultYes
    Test-FfmpegPromptNo
    Test-DenoConsent
    Test-DenoInstall
    Test-DenoWarnings
    Test-PromptFallbackWithoutInput
    Test-PromptReinstallSkipsLauncherQuestion
    Test-PromptReinstallManagedPluginNoRow
    Test-UpdatePromptFlow
    Test-UpdatePromptYtdlpDecline
    Test-UpdatePromptManagedPlugin
    Test-UpdateMenuOperation
    Test-MenuUninstallOperation
    Test-ChecksumMismatch
    Test-Sha256FallbackWithoutGetFileHash
    Test-MissingArchive
    Test-SmokeRollback
    Test-UninstallPreservesData
    Test-ManifestSpecialPaths
    Test-CustomBinDirAndUninstall
    Test-UninstallDryRunNoWrite
    Test-CorruptManifestRefusesUninstall
    Test-NoYtdlpSlim
    Test-UninstallUnmanagedPreserved
    Test-ManifestMissingRefusesUninstall
    Test-ReinstallPreservesYtdlpOwnership
    Test-SameVersionRepairsStaleBinary
    Test-StagedVersionMismatch
    Test-LegacyBinaryCompatibility
    Test-IncompatibleBinaryRejected
    Test-UpdateDoesNotInvokePackageManager
    Test-UpdateRejectsInstallFlags
    Test-PathYtdlpReusedNotDuplicated
    Test-NoPathYtdlpKeepsManagedBehavior
    Test-ManagedUpgradeKeepsManagedWithPathYtdlp
    Test-PostSwapSmokeRollback
    Test-DryRunSlimWithoutMpv
    Test-UninstallPreservesUnrelatedPathEntry
    Test-PluginInstall
    Test-PluginSubdirLayout
    Test-UpgradeCleansFlatLayout
    Test-PluginInventory
    Test-AppFileOwnership
    Test-ForceRecovery
    Test-RefreshRollback
    Test-UninstallRemovesEmptySubdir
    Test-OrphanFlatPluginBackedUp
    Test-PluginConflict
    Test-DuplicateChecksum
    Test-ArchiveTraversal
    [Console]::Out.WriteLine('')
    [Console]::Out.WriteLine("$($script:Pass) passed, $($script:Fail) failed")
    if ($script:Fail -ne 0) { exit 1 }
    exit 0
} finally {
    $env:PATH = $originalPath
    if (Test-Path -LiteralPath $script:Root) {
        Remove-Item -LiteralPath $script:Root -Recurse -Force -ErrorAction SilentlyContinue
    }
}
