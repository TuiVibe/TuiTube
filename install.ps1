# TuiTube one-line installer for Windows (PowerShell 5.1+).
# Windows/MSYS2 users run this script from PowerShell; Linux/WSL users run install.sh.
[CmdletBinding()]
param(
    [string]$Version = '',
    [string]$InstallDir = '',
    [string]$BinDir = '',
    [switch]$WithYtdlp,
    [switch]$NoYtdlp,
    [switch]$InstallMpv,
    [switch]$InstallFfmpeg,
    [switch]$InstallDeno,
    [switch]$Update,
    [switch]$InstallPlugin,
    [switch]$Uninstall,
    [switch]$DryRun,
    [switch]$Yes,
    [switch]$Force,
    [switch]$Help
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$script:RequestedInstallDir = $InstallDir
$script:RequestedBinDir = $BinDir
try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
} catch {
}

$script:Prog = 'install.ps1'
$script:DefaultFallbackTag = 'v0.1.6'
$script:DefaultReleasesApiUrl = 'https://api.github.com/repos/TuiVibe/TuiTube/releases?per_page=20'
$script:DefaultReleasesAtomUrl = 'https://github.com/TuiVibe/TuiTube/releases.atom'
$script:DefaultReleasesBaseUrl = 'https://github.com/TuiVibe/TuiTube/releases/download'
$script:DefaultYtdlpReleasesBaseUrl = 'https://github.com/yt-dlp/yt-dlp/releases/download'
$script:BundledArchive = 'tuitube-windows-x64-bundled.zip'
$script:SlimArchive = 'tuitube-windows-x64.zip'
$script:ArchiveName = $script:BundledArchive
$script:ArchiveTop = 'tuitube-windows-x64-bundled'
$script:ArchiveIsBundled = $true

$script:TestRoot = $null
$script:LocalAppData = $null
$script:AppData = $null
$script:ConfigDir = $null
$script:CacheDir = $null
$script:InstallDir = $null
$script:BinDir = $null
$script:ShimPath = $null
$script:PluginDir = $null
$script:PluginSubdir = $null
$script:IconPath = $null
$script:YtdlpTarget = $null
$script:UserPathFile = $null
$script:TempRoot = $null

$script:ResolvedVersion = $null
$script:ReleaseBase = $null
$script:ArchiveUrl = $null
$script:SumsUrl = $null
$script:TempDir = $null
$script:StagingDir = $null
$script:StagedApp = $null
$script:BackupDir = $null
$script:ManifestPath = $null
$script:OldManifest = $null
$script:OldManifestOk = $false

$script:MutationStarted = $false
$script:InstallSuccess = $false
$script:AlreadyInstalled = $false
$script:RollbackDone = $false
$script:Cleaned = $false
$script:AppBackedUp = $false
$script:AppSwapped = $false
$script:ShimChanged = $false
$script:ShimExisted = $false
$script:ShimBackupPath = $null
$script:PathChanged = $false
$script:PathOldRaw = $null
$script:PathEntryAdded = $false
$script:YtdlpNewInstalled = $false
$script:YtdlpReplaced = $false
$script:YtdlpReplacedBackup = $null
$script:YtdlpManaged = $false
$script:YtdlpPath = ''
$script:PluginManaged = $false
$script:PluginPaths = @()
$script:ManagedRuntimeDlls = @()
$script:PluginPlan = @()
$script:PluginNewFiles = @()
$script:PluginBackups = @()
$script:PluginForceBackups = @()
$script:PreservedFiles = @()
$script:LauncherDir = $null
$script:LauncherPath = $null
$script:LauncherManaged = $false
$script:LauncherChanged = $false
$script:LauncherExisted = $false
$script:LauncherBackupPath = $null
$script:LauncherWritten = $false
$script:LauncherEnabled = $true
$script:IconAvailable = $false
$script:PromptTestReader = $null
$script:MpvInstalledByInstaller = $false
$script:FfmpegInstalledByInstaller = $false
$script:DenoManager = $null
$script:YtdlpUpdateConsent = $false
$script:YtdlpUpdateAvailable = $false
$script:YtdlpUpdateCurrent = ''
$script:YtdlpUpdateLatest = ''
$script:ManifestStateReady = $false
$script:ExitCode = 0
$script:ColorOut = $false
$script:ColorErr = $false

function Show-Usage {
    @'
TuiTube installer for Windows 10/11 (x86_64, PowerShell 5.1+)

Usage:
  install.ps1 [options]

Options:
  -Version <tag>       Install a specific release tag (for example v0.1.4)
  -InstallDir <dir>    Override the application directory (absolute path)
  -BinDir <dir>        Override the PATH shim directory (absolute path)
  -WithYtdlp           Compatibility no-op; a usable yt-dlp on PATH is reused, otherwise the bundled copy is installed
  -NoYtdlp             Use the slim archive and do not install yt-dlp (requires mpv)
  -InstallMpv          Install mpv with winget/scoop when a slim archive needs it
  -InstallFfmpeg       Install ffmpeg with winget/scoop when missing
  -InstallDeno         Install missing Deno with winget or scoop (requires -Yes)
  -Update              Refresh TuiTube-managed dependencies and app files
  -InstallPlugin       Install the mpv plugin as %APPDATA%\mpv\scripts\tuitube\main.dll with runtime DLLs beside it
  -Uninstall           Remove installer-managed files and the PATH entry
  -DryRun              Print planned actions without changing files or PATH
  -Yes                 Skip prompts and confirm package-manager installation
  -Force               Replace a manual/portable install or conflicting plugin files
  -Help                Show this help and exit

Defaults:
  app:    %LOCALAPPDATA%\TuiTube
  shim:   %LOCALAPPDATA%\TuiTube\bin\tuitube.cmd
  plugin: %APPDATA%\mpv\scripts\tuitube\main.dll (+ runtime DLLs in the same folder)
  yt-dlp: existing PATH copy reused when present; otherwise beside tuitube.exe (bundled archive)
  start menu: %APPDATA%\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk

Update:
  Re-run the same command. Uninstall with -Uninstall.

Environment overrides:
  TUITUBE_RELEASE_BASE_URL, TUITUBE_RELEASES_API_URL,
  TUITUBE_RELEASES_ATOM_URL, TUITUBE_FALLBACK_TAG,
  TUITUBE_YTDLP_BASE_URL, TUITUBE_YTDLP_SUMS_URL,
  TUITUBE_YTDLP_VERSION, TUITUBE_INSTALLER_COLOR.

  TUITUBE_INSTALLER_COLOR=auto|always|never controls ANSI stage colors;
  auto disables them when output is redirected, TERM=dumb, or NO_COLOR is set.

The installer verifies SHA256SUMS.txt before extracting or running anything.
'@ | ForEach-Object { [Console]::Out.WriteLine($_) }
}

function Initialize-Color {
    $mode = $env:TUITUBE_INSTALLER_COLOR
    if ([string]::IsNullOrEmpty($mode)) { $mode = 'auto' }
    switch ($mode.ToLowerInvariant()) {
        'always' {
            $script:ColorOut = $true
            $script:ColorErr = $true
            return
        }
        'never' {
            return
        }
        'auto' {
            if (-not [string]::IsNullOrEmpty($env:NO_COLOR)) { return }
            if ($env:TERM -eq 'dumb') { return }
            try { $script:ColorOut = -not [Console]::IsOutputRedirected } catch { }
            try { $script:ColorErr = -not [Console]::IsErrorRedirected } catch { }
            return
        }
        default {
            Usage-Error 'TUITUBE_INSTALLER_COLOR must be auto, always, or never'
        }
    }
}

function Write-Log([string]$Message) {
    [Console]::Out.WriteLine($Message)
}

function Write-Styled([int]$Stream, [string]$Color, [string]$Prefix, [string]$Message, [bool]$WholeLine = $false) {
    $useColor = $false
    if ($Stream -eq 1) { $useColor = $script:ColorOut } else { $useColor = $script:ColorErr }
    if ($useColor) {
        $esc = [char]27
        if ($WholeLine) {
            $text = "$esc[${Color}m${Prefix} ${Message}$esc[0m"
        } else {
            $text = "$esc[${Color}m${Prefix}$esc[0m ${Message}"
        }
    } else {
        $text = "$Prefix $Message"
    }
    if ($Stream -eq 1) {
        [Console]::Out.WriteLine($text)
    } else {
        [Console]::Error.WriteLine($text)
    }
}

function Write-Check([string]$Message) {
    Write-Styled 1 '36' '[check]' $Message
}

function Write-Download([string]$Message) {
    Write-Styled 1 '34' '[download]' $Message
}

function Write-Verify([string]$Message) {
    Write-Styled 1 '32' '[verify]' $Message
}

function Write-Install([string]$Message) {
    Write-Styled 1 '32' '[install]' $Message
}

function Write-Success([string]$Message) {
    Write-Styled 1 '32' '[success]' $Message $true
}

function Write-Rollback([string]$Message) {
    Write-Styled 1 '35' '[rollback]' $Message
}

function Write-Warn([string]$Message) {
    Write-Styled 2 '33' '[warn]' $Message
}

function Write-Err([string]$Message) {
    Write-Styled 2 '31' '[error]' $Message
}

function Fail([int]$Code, [string]$Stage, [string]$Recovery) {
    Write-Err "Failed stage: $Stage"
    Write-Err "Recovery: $Recovery"
    $ex = New-Object System.Exception($Stage)
    $ex.Data['ExitCode'] = $Code
    $ex.Data['Reported'] = $true
    throw $ex
}

function Usage-Error([string]$Message) {
    Write-Err $Message
    Write-Err "Run '$script:Prog -Help' for usage."
    $ex = New-Object System.Exception($Message)
    $ex.Data['ExitCode'] = 2
    $ex.Data['Reported'] = $true
    throw $ex
}

function Test-PromptSupported {
    if ($script:Yes) { return $false }
    if ($script:DryRun) { return $false }
    if ($script:Uninstall) { return $false }
    if ($env:TUITUBE_TEST_NONINTERACTIVE -eq '1') { return $false }
    if ($env:TUITUBE_TEST_FORCE_PROMPT -eq '1') {
        return (-not [string]::IsNullOrEmpty($env:TUITUBE_TEST_PROMPT_INPUT) -and
            (Test-Path -LiteralPath $env:TUITUBE_TEST_PROMPT_INPUT -PathType Leaf))
    }
    try {
        if ([Console]::IsInputRedirected) { return $false }
        if ([Console]::IsOutputRedirected) { return $false }
    } catch {
        return $false
    }
    return $true
}

function Read-PromptLine {
    if ($env:TUITUBE_TEST_FORCE_PROMPT -eq '1' -and
        -not [string]::IsNullOrEmpty($env:TUITUBE_TEST_PROMPT_INPUT) -and
        (Test-Path -LiteralPath $env:TUITUBE_TEST_PROMPT_INPUT -PathType Leaf)) {
        if ($null -eq $script:PromptTestReader) {
            try {
                $script:PromptTestReader = New-Object IO.StreamReader($env:TUITUBE_TEST_PROMPT_INPUT)
            } catch {
                return $null
            }
        }
        try {
            return $script:PromptTestReader.ReadLine()
        } catch {
            return $null
        }
    }
    try {
        return [Console]::In.ReadLine()
    } catch {
        return $null
    }
}

function Close-PromptReader {
    if ($null -ne $script:PromptTestReader) {
        try { $script:PromptTestReader.Dispose() } catch { }
        $script:PromptTestReader = $null
    }
}

function Show-PromptLine([string]$Message) {
    [void][Console]::Out.WriteLine($Message)
}

# Show-Menu <question> <option1> [option2 ...]
# Renders N numbered options; Enter or empty input selects option 1 everywhere.
# q/EOF cancels (returns $null). Returns the 1-based option number.
function Show-Menu([string]$Question, [string[]]$Options) {
    for ($attempt = 1; $attempt -le 5; $attempt++) {
        Show-PromptLine ''
        Show-PromptLine $Question
        for ($i = 0; $i -lt $Options.Count; $i++) {
            Show-PromptLine ("  {0}) {1}" -f ($i + 1), $Options[$i])
        }
        Show-PromptLine ("Choose [1-{0}, Enter=1]:" -f $Options.Count)
        $line = Read-PromptLine
        if ($null -eq $line) { return $null }
        $line = ([string]$line).Trim()
        if ($line -eq '') { return 1 }
        if ($line -match '^(?i:q|quit|cancel)$') { return $null }
        if ($line -match '^[0-9]+$') {
            $n = 0
            if ([int]::TryParse($line, [ref]$n) -and $n -ge 1 -and $n -le $Options.Count) { return $n }
        }
        Show-PromptLine ("Enter a number from 1 to {0} (or q to cancel)." -f $Options.Count)
    }
    return $null
}

# Write-SummaryRow <label> <value> — aligned two-column row for the proceed summary.
# The column is 20 wide because the longest Windows label is 'Start Menu shortcut' (19 chars).
function Write-SummaryRow([string]$Label, [string]$Value) {
    Show-PromptLine ("  {0,-20}{1}" -f $Label, $Value)
}

function Show-Welcome {
    if ($script:ArchiveIsBundled) {
        $dependencyLine = 'The bundled archive includes mpv and yt-dlp.'
    } else {
        $dependencyLine = 'The slim archive requires mpv on PATH.'
    }
    Show-PromptLine 'TuiTube installer'
    Show-PromptLine ''
    Show-PromptLine "Install location: $($script:InstallDir)"
    Show-PromptLine 'Choose an action and review the plan before continuing.'
    Show-PromptLine 'Press Enter to accept the first option; enter q to cancel.'
    Show-PromptLine $dependencyLine
    if (-not $script:Update) { Show-PromptLine 'A Start Menu shortcut can be created.' }
    if ($script:Update) {
        Show-PromptLine 'Update mode: TuiTube-managed dependencies may be refreshed after confirmation.'
    }
}

function Show-InstallSuccess([bool]$AlreadyInstalled = $false) {
    Show-PromptLine ''
    if ($AlreadyInstalled -or $script:AlreadyInstalled) {
        Write-Success "TuiTube $($script:ResolvedVersion) is already installed; app files were not changed."
    } elseif ($script:AppSwapped -and $script:OldManifestOk -and $null -ne $script:OldManifest -and
        -not [string]::IsNullOrEmpty([string]$script:OldManifest.version)) {
        $oldVersion = [string]$script:OldManifest.version
        if ($oldVersion -ceq $script:ResolvedVersion) {
            Write-Success "TuiTube $($script:ResolvedVersion) reinstalled successfully."
        } else {
            Write-Success "TuiTube updated successfully: $oldVersion -> $($script:ResolvedVersion)."
        }
    } else {
        Write-Success "TuiTube $($script:ResolvedVersion) installed successfully."
    }
    Show-PromptLine ''
    Show-PromptLine ("  {0,-20}{1}" -f 'Location', $script:InstallDir)
    Show-PromptLine ("  {0,-20}{1}" -f 'Command', $script:ShimPath)
    if ($script:LauncherManaged -and (Test-Path -LiteralPath $script:LauncherPath -PathType Leaf)) {
        Show-PromptLine ("  {0,-20}{1}" -f 'Start Menu shortcut', $script:LauncherPath)
    }
    Show-PromptLine ''
    Show-PromptLine 'Open a new PowerShell window, then run: tuitube'
    $quotedShim = $script:ShimPath.Replace("'", "''")
    Show-PromptLine "To start now: & '$quotedShim'"
    if ($script:LauncherManaged -and (Test-Path -LiteralPath $script:LauncherPath -PathType Leaf)) {
        Show-PromptLine 'You can also open TuiTube from the Start Menu.'
    }
    Show-PromptLine 'Update: tuitube --update'
    Show-PromptLine 'Uninstall: tuitube --uninstall'
    Show-PromptLine 'In TuiTube: F1 for shortcuts; Ctrl+, for Settings.'
    if ($script:PluginManaged) { Show-PromptLine 'In mpv: F12 opens TuiTube.' }
}

function Test-Tag([string]$Tag) {
    if ([string]::IsNullOrEmpty($Tag)) { return $false }
    if ($Tag.Contains('..')) { return $false }
    if ($Tag -notmatch '^v?[0-9A-Za-z._-]+$') { return $false }
    $rest = $Tag
    if ($rest.StartsWith('v')) { $rest = $rest.Substring(1) }
    return ($rest.Length -gt 0)
}

function Test-Source([string]$Source) {
    if ([string]::IsNullOrEmpty($Source)) { return $false }
    if ($Source -match '^https?://') { return $true }
    if ($Source -match '^file://') { return $true }
    return [IO.Path]::IsPathRooted($Source)
}

function Normalize-Path([string]$Path) {
    if ([string]::IsNullOrEmpty($Path)) { return '' }
    $full = [IO.Path]::GetFullPath($Path)
    $root = [IO.Path]::GetPathRoot($full)
    if ($full.Length -gt $root.Length) {
        $full = $full.TrimEnd([char[]]@('\', '/'))
    }
    return $full
}

function Test-PathEqual([string]$A, [string]$B) {
    if ([string]::IsNullOrEmpty($A) -or [string]::IsNullOrEmpty($B)) { return $false }
    return [StringComparer]::OrdinalIgnoreCase.Equals((Normalize-Path $A), (Normalize-Path $B))
}

function Test-PathWithin([string]$Child, [string]$Parent) {
    if ([string]::IsNullOrEmpty($Child) -or [string]::IsNullOrEmpty($Parent)) { return $false }
    $c = Normalize-Path $Child
    $p = Normalize-Path $Parent
    if ([StringComparer]::OrdinalIgnoreCase.Equals($c, $p)) { return $true }
    $root = [IO.Path]::GetPathRoot($p)
    if ([StringComparer]::OrdinalIgnoreCase.Equals($p, $root)) { return $true }
    $prefix = $p.TrimEnd([char[]]@('\', '/')) + '\'
    return $c.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)
}

function Test-IsRootPath([string]$Path) {
    $full = Normalize-Path $Path
    $root = [IO.Path]::GetPathRoot($full)
    return [StringComparer]::OrdinalIgnoreCase.Equals($full.TrimEnd([char[]]@('\', '/')), $root.TrimEnd([char[]]@('\', '/')))
}

function Get-NearestExistingParent([string]$Path) {
    $parent = Split-Path -Parent $Path
    if ([string]::IsNullOrEmpty($parent)) { return $Path }
    while (-not (Test-Path -LiteralPath $parent)) {
        $next = Split-Path -Parent $parent
        if ([string]::IsNullOrEmpty($next) -or (Test-PathEqual $next $parent)) { break }
        $parent = $next
    }
    return $parent
}

function Test-WritableTarget([string]$Path, [string]$Label) {
    if (Test-Path -LiteralPath $Path) {
        $item = Get-Item -LiteralPath $Path -Force
        if ($item.PSIsContainer) {
            return
        }
        Fail 4 "$Label exists but is not a directory: $Path" "Move it aside or choose another directory."
    }
    $parent = Get-NearestExistingParent $Path
    if (-not (Test-Path -LiteralPath $parent -PathType Container)) {
        Fail 4 "$Label parent is unavailable: $parent" "Create the parent directory or choose another path."
    }
}

function Get-UserPathRaw {
    if ($script:TestRoot) {
        if (Test-Path -LiteralPath $script:UserPathFile -PathType Leaf) {
            return [IO.File]::ReadAllText($script:UserPathFile)
        }
        return ''
    }
    $value = [Environment]::GetEnvironmentVariable('Path', 'User')
    if ($null -eq $value) { return '' }
    return $value
}

function Set-UserPathRaw([string]$Value) {
    if ($script:TestRoot) {
        $parent = Split-Path -Parent $script:UserPathFile
        if (-not (Test-Path -LiteralPath $parent)) {
            New-Item -ItemType Directory -Path $parent -Force | Out-Null
        }
        [IO.File]::WriteAllText($script:UserPathFile, $Value, (New-Object System.Text.UTF8Encoding($false)))
        return
    }
    [Environment]::SetEnvironmentVariable('Path', $Value, 'User')
}

function Unquote-PathEntry([string]$Entry) {
    $value = $Entry.Trim()
    if ($value.Length -ge 2 -and $value.StartsWith('"') -and $value.EndsWith('"')) {
        $value = $value.Substring(1, $value.Length - 2)
    }
    return $value
}

function Test-PathEntryPresent([string]$Raw, [string]$Entry) {
    if ([string]::IsNullOrEmpty($Raw)) { return $false }
    foreach ($part in ($Raw -split ';')) {
        if (Test-PathEqual (Unquote-PathEntry $part) $Entry) { return $true }
    }
    return $false
}

function Add-UserPathEntry([string]$Entry) {
    $raw = Get-UserPathRaw
    if (Test-PathEntryPresent $raw $Entry) { return $false }
    $new = ''
    if ([string]::IsNullOrEmpty($raw)) {
        $new = $Entry
    } elseif ($raw.EndsWith(';')) {
        $new = $raw + $Entry
    } else {
        $new = $raw + ';' + $Entry
    }
    Set-UserPathRaw $new
    return $true
}

function Remove-UserPathEntry([string]$Entry) {
    $raw = Get-UserPathRaw
    if ([string]::IsNullOrEmpty($raw)) { return $false }
    $parts = $raw -split ';'
    $kept = @()
    $removed = $false
    foreach ($part in $parts) {
        if (Test-PathEqual (Unquote-PathEntry $part) $Entry) {
            $removed = $true
        } else {
            $kept += $part
        }
    }
    if (-not $removed) { return $false }
    Set-UserPathRaw ($kept -join ';')
    return $true
}

function Send-EnvironmentChange {
    if ($script:TestRoot) { return }
    try {
        $source = @'
using System;
using System.Runtime.InteropServices;
namespace TuiTubeInstaller {
    public static class Native {
        [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Auto)]
        public static extern IntPtr SendMessageTimeout(IntPtr hWnd, uint Msg, UIntPtr wParam, string lParam, uint fuFlags, uint uTimeout, out UIntPtr lpdwResult);
    }
}
'@
        try {
            Add-Type -TypeDefinition $source -ErrorAction Stop
        } catch {
            if (-not ([System.Management.Automation.PSTypeName]'TuiTubeInstaller.Native').Type) {
                throw
            }
        }
        $result = [UIntPtr]::Zero
        [void][TuiTubeInstaller.Native]::SendMessageTimeout([IntPtr]0xffff, 0x1A, [UIntPtr]::Zero, 'Environment', 2, 5000, [ref]$result)
    } catch {
        Write-Warn "PATH changed, but broadcasting WM_SETTINGCHANGE failed; open a new shell to pick it up."
    }
}

function Resolve-InstallerPaths {
    $script:TestRoot = $env:TUITUBE_TEST_ROOT
    if (-not [string]::IsNullOrEmpty($script:TestRoot)) {
        if (-not [IO.Path]::IsPathRooted($script:TestRoot)) {
            Usage-Error 'TUITUBE_TEST_ROOT must be an absolute path'
        }
        $script:TestRoot = Normalize-Path $script:TestRoot
        if (Test-IsRootPath $script:TestRoot) {
            Usage-Error 'TUITUBE_TEST_ROOT cannot be a drive root'
        }
        if (-not (Test-Path -LiteralPath $script:TestRoot -PathType Container)) {
            Usage-Error 'TUITUBE_TEST_ROOT must already exist'
        }
        $script:LocalAppData = Join-Path $script:TestRoot 'AppData\Local'
        $script:AppData = Join-Path $script:TestRoot 'AppData\Roaming'
        $script:ConfigDir = Join-Path $script:AppData 'tuitube'
        $script:CacheDir = Join-Path $script:LocalAppData 'tuitube\thumbs'
        $script:PluginDir = Join-Path $script:AppData 'mpv\scripts'
        $script:PluginSubdir = Join-Path $script:PluginDir 'tuitube'
        $script:UserPathFile = Join-Path $script:TestRoot 'user-path.txt'
        $script:TempRoot = Join-Path $script:TestRoot 'tmp'
    } else {
        $script:LocalAppData = $env:LOCALAPPDATA
        $script:AppData = $env:APPDATA
        if ([string]::IsNullOrEmpty($script:LocalAppData)) {
            Fail 4 'LOCALAPPDATA is unavailable' 'Set LOCALAPPDATA and re-run the installer.'
        }
        if ([string]::IsNullOrEmpty($script:AppData)) {
            Fail 4 'APPDATA is unavailable' 'Set APPDATA and re-run the installer.'
        }
        $script:LocalAppData = Normalize-Path $script:LocalAppData
        $script:AppData = Normalize-Path $script:AppData
        $script:ConfigDir = Join-Path $script:AppData 'tuitube'
        $script:CacheDir = Join-Path $script:LocalAppData 'tuitube\thumbs'
        $script:PluginDir = Join-Path $script:AppData 'mpv\scripts'
        $script:PluginSubdir = Join-Path $script:PluginDir 'tuitube'
        $script:TempRoot = $env:TEMP
        if ([string]::IsNullOrEmpty($script:TempRoot)) { $script:TempRoot = [IO.Path]::GetTempPath() }
    }

    $defaultInstallDir = Join-Path $script:LocalAppData 'TuiTube'
    $defaultBinDir = Join-Path $defaultInstallDir 'bin'
    $installDirExplicit = -not [string]::IsNullOrEmpty($script:RequestedInstallDir)
    $binDirExplicit = -not [string]::IsNullOrEmpty($script:RequestedBinDir)
    if ($installDirExplicit) {
        if (-not [IO.Path]::IsPathRooted($script:RequestedInstallDir)) {
            Usage-Error '-InstallDir must be an absolute path'
        }
        $script:InstallDir = Normalize-Path $script:RequestedInstallDir
    } else {
        $script:InstallDir = $defaultInstallDir
    }
    if ($binDirExplicit) {
        if (-not [IO.Path]::IsPathRooted($script:RequestedBinDir)) {
            Usage-Error '-BinDir must be an absolute path'
        }
        $script:BinDir = Normalize-Path $script:RequestedBinDir
    } elseif ($installDirExplicit) {
        $script:BinDir = Join-Path $script:InstallDir 'bin'
    } else {
        $script:BinDir = $defaultBinDir
    }

    if (Test-IsRootPath $script:InstallDir) { Usage-Error '-InstallDir cannot be a drive root' }
    if (Test-IsRootPath $script:BinDir) { Usage-Error '-BinDir cannot be a drive root' }
    if (Test-PathEqual $script:BinDir $script:InstallDir) {
        Usage-Error '-BinDir cannot equal -InstallDir'
    }
    $userProfile = $env:USERPROFILE
    if (-not [string]::IsNullOrEmpty($userProfile)) {
        if (Test-PathEqual $script:InstallDir $userProfile) {
            Usage-Error '-InstallDir cannot be the user profile directory'
        }
        if (Test-PathEqual $script:BinDir $userProfile) {
            Usage-Error '-BinDir cannot be the user profile directory'
        }
    }
    if (Test-PathWithin $script:ConfigDir $script:InstallDir) {
        Usage-Error '-InstallDir cannot contain the TuiTube config directory'
    }
    if (Test-PathWithin $script:InstallDir $script:CacheDir) {
        Usage-Error '-InstallDir cannot be inside the TuiTube cache directory'
    }
    if ((Test-PathWithin $script:CacheDir $script:InstallDir) -and -not (Test-PathEqual $script:InstallDir $defaultInstallDir)) {
        Usage-Error '-InstallDir cannot contain the TuiTube cache directory'
    }
    $localAppDataRoot = $script:LocalAppData
    if (-not [string]::IsNullOrEmpty($localAppDataRoot) -and (Test-PathEqual $script:InstallDir $localAppDataRoot)) {
        Usage-Error '-InstallDir cannot be the LOCALAPPDATA directory'
    }
    $appDataRoot = $script:AppData
    if (-not [string]::IsNullOrEmpty($appDataRoot) -and (Test-PathEqual $script:InstallDir $appDataRoot)) {
        Usage-Error '-InstallDir cannot be the APPDATA directory'
    }
    $script:LauncherDir = Join-Path $script:AppData 'Microsoft\Windows\Start Menu\Programs'
    $script:LauncherPath = Join-Path $script:LauncherDir 'TuiTube.lnk'
    if (Test-PathWithin $script:InstallDir $script:LauncherDir) {
        Usage-Error '-InstallDir cannot contain the Start Menu directory'
    }
    if ($script:TestRoot) {
        foreach ($p in @($script:InstallDir, $script:BinDir, $script:ConfigDir, $script:PluginDir, $script:LauncherDir)) {
            if (-not (Test-PathWithin $p $script:TestRoot)) {
                Usage-Error "Installer path escapes TUITUBE_TEST_ROOT: $p"
            }
        }
    }

    $script:ShimPath = Join-Path $script:BinDir 'tuitube.cmd'
    $script:IconPath = Join-Path $script:InstallDir 'tuitube.ico'
    $script:YtdlpTarget = Join-Path $script:InstallDir 'yt-dlp.exe'
}

function Assert-PowerShellVersion {
    # Invoke-WebRequest/Invoke-RestMethod require PowerShell 3.0+. Fail fast with a
    # clear message instead of a confusing "term is not recognized" error mid-install.
    $ver = $PSVersionTable.PSVersion
    if ($null -eq $ver -or $ver.Major -lt 3) {
        $shown = if ($null -ne $ver) { $ver.ToString() } else { 'unknown' }
        Fail 3 "PowerShell $shown is too old" 'Install Windows Management Framework 5.1 (or run on Windows 10/11, which include it) and re-run the installer.'
    }
}

function Assert-WindowsPlatform {
    if (-not [string]::IsNullOrEmpty($env:TUITUBE_TEST_ROOT)) {
        return
    }
    $onWindows = $false
    try {
        $onWindows = [System.Runtime.InteropServices.RuntimeInformation]::IsOSPlatform(
            [System.Runtime.InteropServices.OSPlatform]::Windows)
    } catch {
        $onWindows = $true
    }
    if (-not $onWindows) {
        Fail 3 'Unsupported operating system' 'Run install.ps1 from Windows PowerShell on Windows 10/11 x64.'
    }
    if (-not [Environment]::Is64BitOperatingSystem) {
        Fail 3 '32-bit Windows is unsupported' 'Use a 64-bit Windows 10/11 installation.'
    }
    $arch = $env:PROCESSOR_ARCHITECTURE
    if ($arch -eq 'ARM64' -or $env:PROCESSOR_ARCHITEW6432 -eq 'ARM64') {
        Fail 3 'Windows ARM64 is unsupported' 'Use the x86_64 Windows release on an x64 PC.'
    }
    if ($arch -ne 'AMD64') {
        Fail 3 "Unsupported Windows architecture: $arch" 'Use a 64-bit x64 Windows 10/11 installation.'
    }
}

function Initialize-Arguments {
    if ($script:Help) {
        Show-Usage
        $ex = New-Object System.Exception('help')
        $ex.Data['ExitCode'] = 0
        $ex.Data['Skip'] = $true
        throw $ex
    }
    if (-not [string]::IsNullOrEmpty($script:Version) -and -not (Test-Tag $script:Version)) {
        Usage-Error "Invalid release tag: $script:Version"
    }
    if ($script:WithYtdlp -and $script:NoYtdlp) {
        Usage-Error '-WithYtdlp and -NoYtdlp cannot be combined'
    }
    if ($script:InstallMpv -and -not $script:Yes) {
        Usage-Error '-InstallMpv requires -Yes to consent to package-manager installation'
    }
    if ($script:InstallFfmpeg -and -not $script:Yes) {
        Usage-Error '-InstallFfmpeg requires -Yes to consent to package-manager installation'
    }
    if ($script:InstallDeno) {
        if (-not $script:Yes) { Usage-Error '-InstallDeno requires -Yes' }
        if ($script:Update -or $script:Uninstall -or $script:NoYtdlp) {
            Usage-Error '-InstallDeno cannot be combined with -Update, -Uninstall or -NoYtdlp'
        }
    }
    if ($script:Update) {
        if ($script:InstallMpv) { Usage-Error '-Update cannot be combined with -InstallMpv' }
        if ($script:InstallFfmpeg) { Usage-Error '-Update cannot be combined with -InstallFfmpeg' }
        if ($script:NoYtdlp) { Usage-Error '-Update cannot be combined with -NoYtdlp' }
    }
    if ($script:Uninstall) {
        if ($script:InstallPlugin) { Usage-Error '-Uninstall cannot be combined with -InstallPlugin' }
        if ($script:InstallMpv) { Usage-Error '-Uninstall cannot be combined with -InstallMpv' }
        if ($script:InstallFfmpeg) { Usage-Error '-Uninstall cannot be combined with -InstallFfmpeg' }
        if ($script:Update) { Usage-Error '-Uninstall cannot be combined with -Update' }
        if ($script:NoYtdlp) { Usage-Error '-Uninstall cannot be combined with -NoYtdlp' }
    }
}

function Get-CommandPath([string]$Name) {
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($null -eq $cmd) { return $null }
    if ($cmd.CommandType -eq 'Application') { return $cmd.Source }
    return $cmd.Name
}

function Test-CommandAvailable([string]$Name) {
    return ($null -ne (Get-Command $Name -ErrorAction SilentlyContinue))
}

function Download-Once([string]$Url, [string]$Destination, [switch]$ApiHeaders) {
    if ($Url -match '^file://') {
        $path = ([Uri]$Url).LocalPath
        if (Test-Path -LiteralPath $path -PathType Leaf) {
            Copy-Item -LiteralPath $path -Destination $Destination -Force
            return 0
        }
        return 2
    }
    if ([IO.Path]::IsPathRooted($Url)) {
        if (Test-Path -LiteralPath $Url -PathType Leaf) {
            Copy-Item -LiteralPath $Url -Destination $Destination -Force
            return 0
        }
        return 2
    }
    if ($Url -notmatch '^https?://') { return 2 }
    $headers = @{}
    if ($ApiHeaders) {
        $headers['User-Agent'] = 'TuiTube-Installer'
        $headers['Accept'] = 'application/vnd.github+json'
    }
    try {
        if ($ApiHeaders) {
            Invoke-RestMethod -Uri $Url -Headers $headers -TimeoutSec 60 |
                ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $Destination -Encoding UTF8
        } else {
            Invoke-WebRequest -Uri $Url -Headers $headers -TimeoutSec 300 -UseBasicParsing -OutFile $Destination
        }
        return 0
    } catch {
        $response = $null
        try { $response = $_.Exception.Response } catch { }
        if ($null -ne $response -and $null -ne $response.StatusCode) {
            $code = [int]$response.StatusCode
            if ($code -eq 404 -or $code -eq 410) { return 2 }
        }
        return 1
    }
}

function Download-Retry([string]$Url, [string]$Destination, [int]$Attempts = 3, [switch]$ApiHeaders) {
    for ($i = 1; $i -le $Attempts; $i++) {
        $rc = Download-Once -Url $Url -Destination $Destination -ApiHeaders:$ApiHeaders
        if ($rc -eq 0) { return 0 }
        if ($rc -eq 2) { return 2 }
        if ($i -lt $Attempts) {
            switch ($i) {
                1 { Start-Sleep -Seconds 2 }
                2 { Start-Sleep -Seconds 4 }
                default { Start-Sleep -Seconds 8 }
            }
        }
    }
    return 1
}

function Download-Required([string]$Url, [string]$Destination, [string]$Label) {
    Write-Download "Downloading ${Label}: $Url"
    $rc = Download-Retry -Url $Url -Destination $Destination -Attempts 3
    switch ($rc) {
        0 { return }
        2 { Fail 5 "$Label was not found" 'Check the tag or URL, then re-run.' }
        default { Fail 5 "$Label download failed" 'Check your network/proxy and re-run, or pass -Version <tag>.' }
    }
}

function Resolve-ReleaseFromApi([object]$Releases, [string]$Archive) {
    $best = $null
    $bestDate = $null
    foreach ($release in @($Releases)) {
        if ($null -eq $release) { continue }
        if ($release.draft -eq $true -or $release.prerelease -eq $true) { continue }
        $names = @()
        foreach ($asset in @($release.assets)) {
            if ($null -ne $asset -and $null -ne $asset.name) { $names += [string]$asset.name }
        }
        if (-not ($names -contains $Archive)) { continue }
        if (-not ($names -contains 'SHA256SUMS.txt')) { continue }
        $tag = [string]$release.tag_name
        if (-not (Test-Tag $tag)) { continue }
        $date = [string]$release.published_at
        if ([string]::IsNullOrEmpty($date)) { $date = [string]$release.created_at }
        if ($null -eq $best -or $date -gt $bestDate) {
            $best = $tag
            $bestDate = $date
        }
    }
    return $best
}

function Resolve-ReleaseFromAtom([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { return $null }
    $text = [IO.File]::ReadAllText($Path)
    foreach ($match in [regex]::Matches($text, 'releases/tag/([^"''<>\s]+)')) {
        $tag = [System.Net.WebUtility]::HtmlDecode($match.Groups[1].Value)
        # The Atom feed has no prerelease flag. Our prerelease tags contain a hyphen.
        if ($tag -notlike '*-*' -and (Test-Tag $tag)) { return $tag }
    }
    return $null
}

function Resolve-Release {
    $apiUrl = $env:TUITUBE_RELEASES_API_URL
    if ([string]::IsNullOrEmpty($apiUrl)) { $apiUrl = $script:DefaultReleasesApiUrl }
    $atomUrl = $env:TUITUBE_RELEASES_ATOM_URL
    if ([string]::IsNullOrEmpty($atomUrl)) { $atomUrl = $script:DefaultReleasesAtomUrl }
    $fallback = $env:TUITUBE_FALLBACK_TAG
    if ($null -eq $fallback) { $fallback = $script:DefaultFallbackTag }
    if (-not (Test-Source $apiUrl)) { Usage-Error 'TUITUBE_RELEASES_API_URL must be an HTTP(S), file://, or absolute path' }
    if (-not (Test-Source $atomUrl)) { Usage-Error 'TUITUBE_RELEASES_ATOM_URL must be an HTTP(S), file://, or absolute path' }

    if (-not [string]::IsNullOrEmpty($script:Version)) {
        $script:ResolvedVersion = $script:Version
        return
    }

    Write-Check 'Resolving the newest stable release with a Windows archive'
    $jsonPath = Join-Path $script:TempDir 'releases.json'
    $rc = Download-Retry -Url $apiUrl -Destination $jsonPath -Attempts 1 -ApiHeaders
    if ($rc -eq 0) {
        try {
            $releases = Get-Content -LiteralPath $jsonPath -Raw | ConvertFrom-Json
            $script:ResolvedVersion = Resolve-ReleaseFromApi $releases $script:ArchiveName
        } catch {
            $script:ResolvedVersion = $null
        }
    }

    if ([string]::IsNullOrEmpty($script:ResolvedVersion)) {
        Write-Warn 'Release API unavailable or unusable; trying the Atom feed'
        $atomPath = Join-Path $script:TempDir 'releases.atom'
        $rc = Download-Retry -Url $atomUrl -Destination $atomPath -Attempts 1
        if ($rc -eq 0) {
            $script:ResolvedVersion = Resolve-ReleaseFromAtom $atomPath
        }
    }

    if ([string]::IsNullOrEmpty($script:ResolvedVersion) -and -not [string]::IsNullOrEmpty($fallback)) {
        if ($fallback -notlike '*-*' -and (Test-Tag $fallback)) {
            $script:ResolvedVersion = $fallback
            Write-Warn "Using embedded fallback tag $fallback"
        }
    }
    if ([string]::IsNullOrEmpty($script:ResolvedVersion)) {
        Fail 5 'Could not resolve a TuiTube release' 'Re-run with -Version <tag> after checking your network.'
    }
}

function Select-Archive {
    if ($script:NoYtdlp) {
        if (-not (Test-CommandAvailable 'mpv') -and -not $script:InstallMpv) {
            Fail 4 'The slim Windows archive requires mpv on PATH' 'Install mpv or omit -NoYtdlp to use the bundled archive.'
        }
        $script:ArchiveName = $script:SlimArchive
        $script:ArchiveTop = 'tuitube-windows-x64'
        $script:ArchiveIsBundled = $false
        $script:ResolvedVersion = $null
        $script:ArchiveUrl = $null
        $script:SumsUrl = $null
    } else {
        $script:ArchiveName = $script:BundledArchive
        $script:ArchiveTop = 'tuitube-windows-x64-bundled'
        $script:ArchiveIsBundled = $true
    }
}

function Set-ReleaseUrls {
    $base = $env:TUITUBE_RELEASE_BASE_URL
    if (-not [string]::IsNullOrEmpty($base)) {
        if (-not (Test-Source $base)) { Usage-Error 'TUITUBE_RELEASE_BASE_URL must be an HTTP(S), file://, or absolute path' }
        $script:ReleaseBase = $base.TrimEnd('/', '\')
    } else {
        $script:ReleaseBase = "$($script:DefaultReleasesBaseUrl)/$($script:ResolvedVersion)"
    }
    $script:ArchiveUrl = "$($script:ReleaseBase)/$($script:ArchiveName)"
    $script:SumsUrl = "$($script:ReleaseBase)/SHA256SUMS.txt"
}

function Get-ExpectedChecksum([string]$SumsPath, [string]$Target) {
    $count = 0
    $digest = $null
    foreach ($line in [IO.File]::ReadAllLines($SumsPath)) {
        $clean = $line.TrimEnd("`r")
        $m = [regex]::Match($clean, '^([0-9A-Fa-f]+)[ \t]+(.+)$')
        if (-not $m.Success) { continue }
        $name = $m.Groups[2].Value.TrimStart()
        if ($name.StartsWith('*')) { $name = $name.Substring(1) }
        if ($name -ceq $Target) {
            $count++
            if ($m.Groups[1].Value.Length -eq 64) {
                $digest = $m.Groups[1].Value.ToLowerInvariant()
            } else {
                return $null
            }
        }
    }
    if ($count -ne 1) { return $null }
    return $digest
}

function Get-Sha256FileHash([string]$LiteralPath) {
    # Get-FileHash requires PowerShell 4.0; fall back to .NET so updates keep
    # working on older Windows PowerShell installs (returns uppercase hex like Get-FileHash).
    # TUITUBE_TEST_NO_GETFILEHASH forces the fallback for tests.
    if ([string]::IsNullOrEmpty($env:TUITUBE_TEST_NO_GETFILEHASH) -and
        (Get-Command Get-FileHash -ErrorAction SilentlyContinue)) {
        return (Get-FileHash -LiteralPath $LiteralPath -Algorithm SHA256).Hash
    }
    $sha = [System.Security.Cryptography.SHA256Managed]::Create()
    $stream = $null
    try {
        $stream = [System.IO.File]::OpenRead($LiteralPath)
        $bytes = $sha.ComputeHash($stream)
    } finally {
        if ($null -ne $stream) { $stream.Dispose() }
        $sha.Dispose()
    }
    return ([System.BitConverter]::ToString($bytes)).Replace('-', '')
}

function Verify-Checksum([string]$FilePath, [string]$SumsPath, [string]$Name, [string]$Label) {
    $expected = Get-ExpectedChecksum $SumsPath $Name
    if ([string]::IsNullOrEmpty($expected)) {
        Fail 6 "No unique valid checksum for $Name" 'Verify SHA256SUMS.txt was published for this release; do not bypass verification.'
    }
    $actual = (Get-Sha256FileHash $FilePath).ToLowerInvariant()
    if ($actual -ne $expected) {
        Fail 6 "$Label checksum mismatch" 'Delete the partial download and re-run; report the release if this persists.'
    }
    Write-Verify "$Label checksum verified."
}

function Get-YtdlpUrls {
    $base = $env:TUITUBE_YTDLP_BASE_URL
    $sums = $env:TUITUBE_YTDLP_SUMS_URL
    $version = $env:TUITUBE_YTDLP_VERSION
    if (-not [string]::IsNullOrEmpty($version) -and -not (Test-Tag $version)) {
        Usage-Error 'TUITUBE_YTDLP_VERSION is not a valid tag'
    }
    if (-not [string]::IsNullOrEmpty($base)) {
        if (-not (Test-Source $base)) { Usage-Error 'TUITUBE_YTDLP_BASE_URL must be an HTTP(S), file://, or absolute path' }
        $base = $base.TrimEnd('/', '\')
    } else {
        if ([string]::IsNullOrEmpty($version)) {
            $latestPath = Join-Path $script:TempDir 'ytdlp-release.json'
            $rc = Download-Retry -Url 'https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest' -Destination $latestPath -Attempts 1 -ApiHeaders
            if ($rc -eq 0) {
                try {
                    $latest = Get-Content -LiteralPath $latestPath -Raw | ConvertFrom-Json
                    $version = [string]$latest.tag_name
                    if (-not (Test-Tag $version)) { $version = $null }
                } catch {
                    $version = $null
                }
            }
        }
        if (-not [string]::IsNullOrEmpty($version)) {
            $base = "$($script:DefaultYtdlpReleasesBaseUrl)/$version"
        } else {
            $base = 'https://github.com/yt-dlp/yt-dlp/releases/latest/download'
        }
    }
    if (-not [string]::IsNullOrEmpty($sums)) {
        if (-not (Test-Source $sums)) { Usage-Error 'TUITUBE_YTDLP_SUMS_URL must be an HTTP(S), file://, or absolute path' }
    } else {
        $sums = "$base/SHA2-256SUMS"
    }
    return @{ Base = $base; Sums = $sums }
}

function New-TempDir {
    if (-not [string]::IsNullOrEmpty($script:TempDir)) { return }
    if ([string]::IsNullOrEmpty($script:TempRoot)) {
        $script:TempRoot = [IO.Path]::GetTempPath()
    }
    if (-not (Test-Path -LiteralPath $script:TempRoot)) {
        New-Item -ItemType Directory -Path $script:TempRoot -Force | Out-Null
    }
    $path = Join-Path $script:TempRoot ("tuitube." + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $path | Out-Null
    $script:TempDir = $path
    $script:PluginSourceDir = Join-Path $path 'plugin-source'
    $script:PluginNewFiles = @()
    $script:PluginBackups = @()
    $script:PluginForceBackups = @()
}

function Read-Manifest([string]$Path) {
    try {
        $obj = [IO.File]::ReadAllText($Path) | ConvertFrom-Json
    } catch {
        return $null
    }
    if ($null -eq $obj) { return $null }
    if ($obj.schema_version -ne 1) { return $null }
    if ([string]::IsNullOrEmpty([string]$obj.install_dir)) { return $null }
    if (-not (Test-PathEqual ([string]$obj.install_dir) $script:InstallDir)) { return $null }
    return $obj
}

function Apply-ManifestBinDir([object]$Manifest) {
    if ($null -eq $Manifest) { return }
    if (-not [string]::IsNullOrEmpty($script:RequestedBinDir)) { return }
    $binDir = [string]$Manifest.bin_dir
    $shimPath = [string]$Manifest.shim_path
    if ([string]::IsNullOrEmpty($binDir)) { return }
    if (-not [IO.Path]::IsPathRooted($binDir)) { return }
    if ([string]::IsNullOrEmpty($shimPath)) { return }
    if (-not (Test-PathEqual $shimPath (Join-Path $binDir 'tuitube.cmd'))) { return }
    $binDir = Normalize-Path $binDir
    if (Test-IsRootPath $binDir) { return }
    if (Test-PathEqual $binDir $script:InstallDir) { return }
    $userProfile = $env:USERPROFILE
    if (-not [string]::IsNullOrEmpty($userProfile) -and (Test-PathEqual $binDir $userProfile)) { return }
    if ($script:TestRoot -and -not (Test-PathWithin $binDir $script:TestRoot)) { return }
    $script:BinDir = $binDir
    $script:ShimPath = Join-Path $script:BinDir 'tuitube.cmd'
}

function Get-ManifestArray([object]$Manifest, [string]$Name) {
    $result = @()
    if ($null -eq $Manifest) { return $result }
    $value = $Manifest.$Name
    foreach ($item in @($value)) {
        if ($null -ne $item) { $result += [string]$item }
    }
    return $result
}

function Prepare-ManifestState {
    if ($script:ManifestStateReady) { return }
    $script:ManifestStateReady = $true
    $script:ManifestPath = Join-Path $script:InstallDir '.tuitube-install.json'
    $script:OldManifest = $null
    $script:OldManifestOk = $false
    if (Test-Path -LiteralPath $script:ManifestPath -PathType Leaf) {
        $script:OldManifest = Read-Manifest $script:ManifestPath
        if ($null -ne $script:OldManifest) {
            $script:OldManifestOk = $true
        } elseif (-not $script:Force) {
            Fail 4 "Existing install manifest is invalid: $($script:ManifestPath)" 'Re-run with -Force to back up the directory and reinstall.'
        } else {
            Write-Warn 'Existing install manifest is invalid; -Force will back it up with the app'
        }
    }

    if (Test-Path -LiteralPath $script:InstallDir) {
        if (-not (Get-Item -LiteralPath $script:InstallDir -Force).PSIsContainer) {
            Fail 4 "Install path exists but is not a directory: $($script:InstallDir)" 'Move it aside or choose another -InstallDir.'
        }
        $portable = Join-Path $script:InstallDir 'tuitube_portable_mode.txt'
        if (Test-Path -LiteralPath $portable -PathType Leaf) {
            Fail 4 "Portable TuiTube install detected: $($script:InstallDir)" 'Update that portable install manually, or remove tuitube_portable_mode.txt and re-run.'
        }
        if (-not $script:OldManifestOk) {
            $hasExe = Test-Path -LiteralPath (Join-Path $script:InstallDir 'tuitube.exe') -PathType Leaf
            $hasAny = $false
            foreach ($child in @(Get-ChildItem -LiteralPath $script:InstallDir -Force -ErrorAction SilentlyContinue)) {
                if (Test-PathEqual $child.FullName $script:CacheDir) { continue }
                $hasAny = $true
                break
            }
            if ($hasExe -or $hasAny) {
                if (-not $script:Force) {
                    Fail 4 "Existing non-managed install directory: $($script:InstallDir)" 'Move it aside, or re-run with -Force to back it up and replace it.'
                }
                Write-Warn "Replacing a non-managed install because -Force was supplied: $($script:InstallDir)"
            }
        }
    }
}

function Test-DestinationPreflight {
    if ((Test-Path -LiteralPath $script:InstallDir) -and -not (Get-Item -LiteralPath $script:InstallDir -Force).PSIsContainer) {
        Fail 4 "Install path exists but is not a directory: $($script:InstallDir)" 'Move it aside or choose another -InstallDir.'
    }
    if ((Test-Path -LiteralPath $script:BinDir) -and -not (Get-Item -LiteralPath $script:BinDir -Force).PSIsContainer) {
        Fail 4 "PATH shim directory exists but is not a directory: $($script:BinDir)" 'Move it aside or choose another -BinDir.'
    }
    Test-WritableTarget $script:InstallDir 'Install directory'
    Test-WritableTarget $script:BinDir 'PATH shim directory'
    if ($script:InstallPlugin) {
        Test-WritableTarget $script:PluginDir 'mpv plugin directory'
    }
    $existing = Get-Command 'tuitube' -ErrorAction SilentlyContinue
    if ($null -ne $existing -and $existing.CommandType -eq 'Application') {
        $resolved = $existing.Source
        if (-not (Test-PathEqual $resolved $script:ShimPath) -and -not (Test-PathWithin $resolved $script:InstallDir)) {
            Fail 4 "PATH already resolves tuitube to an unrelated executable: $resolved" 'Move the conflicting executable or adjust PATH; -Force does not override this conflict.'
        }
    }
    if (Test-Path -LiteralPath $script:ShimPath -PathType Container) {
        Fail 4 "PATH shim path is a directory: $($script:ShimPath)" 'Move it aside, then re-run.'
    }
    if (Test-Path -LiteralPath $script:ShimPath -PathType Leaf) {
        $content = [IO.File]::ReadAllText($script:ShimPath)
        $expected = '"' + (Join-Path $script:InstallDir 'tuitube.exe') + '" %*'
        if ($content -cne $expected) {
            Fail 4 "PATH shim exists with unrelated content: $($script:ShimPath)" 'Move it aside, then re-run.'
        }
    }
}

function Test-MpvInitial {
    $script:MpvPending = $false
    if ($script:ArchiveIsBundled -and -not $script:InstallMpv) {
        Write-Check 'Using the bundled archive; mpv.exe and yt-dlp.exe will be installed beside tuitube.exe'
        return
    }
    if (Test-CommandAvailable 'mpv') {
        Write-Check "mpv found at $(Get-CommandPath 'mpv')"
        return
    }
    if (Test-CommandAvailable 'vlc') {
        Write-Warn 'vlc is present, but mpv is still required for TuiTube plugin playback'
    }
    if ($script:InstallMpv) {
        $script:MpvPending = $true
        Write-Check 'mpv is missing; package-manager installation was explicitly requested'
        return
    }
    Write-Err 'mpv is required for the slim archive but was not found on PATH'
    Write-Err '  winget: winget install --id shinchiro.mpv --silent --accept-package-agreements --accept-source-agreements'
    Write-Err '  scoop:  scoop install mpv'
    Write-Err 'Re-run with -InstallMpv -Yes to opt into package-manager installation.'
    Fail 4 'Missing mpv' 'Install mpv with the command above, then re-run the installer.'
}

function Install-MpvPackage {
    if (-not $script:MpvPending) { return }
    $manager = $null
    if (Test-CommandAvailable 'winget') { $manager = 'winget' }
    elseif (Test-CommandAvailable 'scoop') { $manager = 'scoop' }
    else {
        Fail 4 'No supported package manager found for mpv' 'Install mpv manually with winget or scoop, then re-run.'
    }
    Write-Install "Installing mpv with $manager (explicit -InstallMpv -Yes)"
    $rc = 0
    if ($manager -eq 'winget') {
        & winget install --id shinchiro.mpv --silent --accept-package-agreements --accept-source-agreements
        $rc = $LASTEXITCODE
    } else {
        & scoop install mpv
        $rc = $LASTEXITCODE
    }
    if ($rc -ne 0) {
        Write-Err 'mpv installation failed. System package state may have changed.'
        Fail 4 'mpv package-manager installation failed' 'Run the package-manager command manually, then re-run the installer.'
    }
    $script:MpvInstalledByInstaller = $true
    if (-not (Test-CommandAvailable 'mpv')) {
        Fail 4 'mpv is still missing after package installation' 'Check your package manager output, then re-run the installer.'
    }
    Write-Install "mpv installed at $(Get-CommandPath 'mpv')"
}

function Install-FfmpegPackage {
    if (-not $script:InstallFfmpeg) { return }
    if (Test-CommandAvailable 'ffmpeg') {
        Write-Check "ffmpeg found at $(Get-CommandPath 'ffmpeg')"
        return
    }
    $manager = $null
    if (Test-CommandAvailable 'winget') { $manager = 'winget' }
    elseif (Test-CommandAvailable 'scoop') { $manager = 'scoop' }
    else {
        Write-Warn 'No supported package manager found for ffmpeg; skipping'
        Write-Warn 'Install ffmpeg manually with winget or scoop'
        return
    }
    Write-Install "Installing ffmpeg with $manager (explicit consent)"
    $rc = 0
    if ($manager -eq 'winget') {
        & winget install --id Gyan.FFmpeg --silent --accept-package-agreements --accept-source-agreements
        $rc = $LASTEXITCODE
    } else {
        & scoop install ffmpeg
        $rc = $LASTEXITCODE
    }
    if ($rc -ne 0) {
        Write-Warn 'ffmpeg installation failed; downloads will use the single-file fallback'
        return
    }
    if (Test-CommandAvailable 'ffmpeg') {
        $script:FfmpegInstalledByInstaller = $true
        Write-Install "ffmpeg installed at $(Get-CommandPath 'ffmpeg')"
    } else {
        Write-Warn 'ffmpeg is still missing after package installation; downloads will use the single-file fallback'
    }
}

function Test-DenoOnPath {
    return ($null -ne (Get-Command deno -CommandType Application -ErrorAction SilentlyContinue))
}

function Get-DenoManager {
    foreach ($name in 'winget','scoop') {
        $cmd = Get-Command $name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($cmd) { return $cmd.Path }
    }
}

function Install-DenoPackage {
    if ($script:Update -or $script:NoYtdlp) { return }
    $guide = 'https://docs.deno.com/runtime/getting_started/installation/'
    try {
        if (Test-DenoOnPath) {
            Write-Check 'Deno found on PATH'
            return
        }
        if (-not $script:InstallDeno) {
            Write-Warn "Deno not found on PATH. For YouTube, use a configured JS runtime or install Deno from $guide"
            return
        }
        # Keep the manager shown at confirmation, even if PATH changes during setup.
        $manager = $script:DenoManager
        if (-not $manager) { $manager = Get-DenoManager }
        if (-not $manager) {
            Write-Warn "Neither winget nor scoop is available. Install Deno manually from $guide"
            return
        }
        $name = [IO.Path]::GetFileNameWithoutExtension($manager)
        if ($script:DryRun) {
            Write-Check "Deno not found on PATH. Setup would install Deno with $name."
            return
        }
        Write-Install "Installing Deno with $name (explicit consent)"
        if ($name -eq 'winget') {
            & $manager install --id DenoLand.Deno --exact --silent --accept-package-agreements --accept-source-agreements
        } else {
            & $manager install deno
        }
        if ($LASTEXITCODE -ne 0) {
            Write-Warn "Deno installation failed. Install manually from $guide"
        } elseif (Test-DenoOnPath) {
            Write-Check 'Deno found on PATH'
        } else {
            Write-Warn "Deno still missing from PATH. Reopen the terminal or desktop session and restart mpv. See $guide"
        }
    } catch {
        Write-Warn "Deno setup failed. $($_.Exception.Message) Install manually from $guide"
    }
}

function Get-DependencyClass([string]$Path, [bool]$Managed) {
    if ($Managed) { return 'tuitube-managed' }
    if ([string]::IsNullOrEmpty($Path) -or -not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return 'missing'
    }
    $lower = $Path.ToLowerInvariant()
    if ($lower.Contains('\winget\links\') -or $lower.Contains('\winget\packages\') -or
        $lower.Contains('\scoop\shims\') -or $lower.Contains('\scoop\apps\') -or
        $lower.Contains('\chocolatey\bin\')) {
        return 'package-manager-managed'
    }
    return 'external'
}

# Probe-YtdlpUpdate — read-only check run before the interactive prompt batch so the
# yt-dlp question can be asked (and answered) up front, before any mutation. When a
# TuiTube-managed yt-dlp update is available, sets YtdlpUpdateAvailable plus the
# current/latest version strings used in the question and the summary.
function Probe-YtdlpUpdate {
    $script:YtdlpUpdateAvailable = $false
    $script:YtdlpUpdateCurrent = ''
    $script:YtdlpUpdateLatest = ''
    if (-not $script:OldManifestOk -or $null -eq $script:OldManifest) { return }
    $path = [string]$script:OldManifest.ytdlp_path
    $managed = ($script:OldManifest.ytdlp_managed -eq $true) -and
               -not [string]::IsNullOrEmpty($path) -and
               (Test-PathEqual $path $script:YtdlpTarget)
    if ((Get-DependencyClass $path $managed) -ne 'tuitube-managed') { return }
    $current = ''
    try { $current = (& $path --version 2>$null | Select-Object -First 1) } catch { $current = '' }
    $urls = Get-YtdlpUrls
    $latest = $env:TUITUBE_YTDLP_VERSION
    if ([string]::IsNullOrEmpty($latest)) { $latest = Split-Path -Leaf $urls.Base }
    if ($latest -eq 'download') { $latest = 'unknown' }
    if (-not [string]::IsNullOrEmpty($current) -and $current -eq $latest) { return }
    $script:YtdlpUpdateAvailable = $true
    $script:YtdlpUpdateCurrent = $(if ([string]::IsNullOrEmpty($current)) { 'unknown' } else { $current })
    $script:YtdlpUpdateLatest = $latest
}

function Update-ManagedYtdlp {
    if (-not $script:OldManifestOk -or $null -eq $script:OldManifest) { return }
    $path = [string]$script:OldManifest.ytdlp_path
    $managed = ($script:OldManifest.ytdlp_managed -eq $true) -and
               -not [string]::IsNullOrEmpty($path) -and
               (Test-PathEqual $path $script:YtdlpTarget)
    $class = Get-DependencyClass $path $managed
    switch ($class) {
        'tuitube-managed' {
            $current = ''
            try { $current = (& $path --version 2>$null | Select-Object -First 1) } catch { $current = '' }
            $urls = Get-YtdlpUrls
            $latest = $env:TUITUBE_YTDLP_VERSION
            if ([string]::IsNullOrEmpty($latest)) { $latest = Split-Path -Leaf $urls.Base }
            if ($latest -eq 'download') { $latest = 'unknown' }
            if (-not [string]::IsNullOrEmpty($current) -and $current -eq $latest) {
                Write-Check "yt-dlp is already current ($current)"
                return
            }
            # Consent is collected up front in the interactive prompt batch;
            # this function never prompts itself.
            if (-not $script:YtdlpUpdateConsent) {
                if (Test-PromptSupported) {
                    Write-Check 'yt-dlp update declined'
                } else {
                    Write-Check 'yt-dlp update skipped in non-interactive mode'
                }
                return
            }
            $download = Join-Path $script:TempDir 'yt-dlp.exe'
            $sums = Join-Path $script:TempDir 'SHA2-256SUMS'
            Download-Required "$($urls.Base)/yt-dlp.exe" $download 'yt-dlp'
            Download-Required $urls.Sums $sums 'yt-dlp checksums'
            Verify-Checksum $download $sums 'yt-dlp.exe' 'yt-dlp'
            [void](Test-StagedExecutable $download '--version' 'Downloaded yt-dlp')
            $script:YtdlpRefresh = $download
        }
        'package-manager-managed' {
            Write-Check 'yt-dlp is managed by the package manager; skipping update. Update it with: winget upgrade --id yt-dlp.yt-dlp (or scoop update yt-dlp)'
        }
        'external' {
            Write-Check "yt-dlp: external copy left unchanged at $path"
        }
        default {
            Write-Warn 'yt-dlp is missing; skipping. Run the installer to install it.'
        }
    }
}

function Report-UpdateDependencies {
    $mpv = Get-CommandPath 'mpv'
    if ([string]::IsNullOrEmpty($mpv)) {
        $bundledMpv = Join-Path $script:InstallDir 'mpv.exe'
        $managedFiles = if ($script:OldManifestOk -and $null -ne $script:OldManifest) { Get-ManifestArray $script:OldManifest 'managed_files' } else { @() }
        if ((Test-Path -LiteralPath $bundledMpv -PathType Leaf) -and ($managedFiles -contains 'mpv.exe')) {
            Write-Check "bundled mpv is current with TuiTube $($script:ResolvedVersion)"
        } else {
            Write-Warn 'mpv is missing; skipping. Run the installer to install it.'
        }
    } elseif ((Get-DependencyClass $mpv $false) -eq 'package-manager-managed') {
        Write-Check 'mpv is package-manager-managed; update it with your package manager'
    } else {
        Write-Check "mpv: external copy left unchanged at $mpv"
    }
    $ffmpeg = Get-CommandPath 'ffmpeg'
    if ([string]::IsNullOrEmpty($ffmpeg)) {
        Write-Warn 'ffmpeg is missing; downloads will use the single-file fallback (often 360p)'
    } elseif ((Get-DependencyClass $ffmpeg $false) -eq 'package-manager-managed') {
        Write-Check 'ffmpeg is package-manager-managed; update it with your package manager'
    } else {
        Write-Check "ffmpeg: external copy left unchanged at $ffmpeg"
    }
}

function Invoke-TestProcess([string]$Path, [string]$Arguments, [string]$WorkingDirectory) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $extension = [IO.Path]::GetExtension($Path).ToLowerInvariant()
    if ($extension -eq '.cmd' -or $extension -eq '.bat') {
        $psi.FileName = $env:ComSpec
        if ([string]::IsNullOrEmpty($psi.FileName)) { $psi.FileName = 'cmd.exe' }
        $psi.Arguments = '/d /s /c ""' + $Path + '" ' + $Arguments + '"'
    } else {
        $psi.FileName = $Path
        $psi.Arguments = $Arguments
    }
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.WorkingDirectory = $WorkingDirectory
    $process = New-Object System.Diagnostics.Process
    $process.StartInfo = $psi
    [void]$process.Start()
    $stdout = $process.StandardOutput.ReadToEnd()
    $stderr = $process.StandardError.ReadToEnd()
    $process.WaitForExit()
    return [pscustomobject]@{ ExitCode = $process.ExitCode; StdOut = $stdout; StdErr = $stderr }
}

function Test-StagedExecutable([string]$Path, [string]$Arguments, [string]$Label) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        Fail 7 "$Label is missing from the archive" 'Report the release; the archive is incomplete.'
    }
    if ($env:TUITUBE_TEST_ROOT -and $env:TUITUBE_TEST_REAL_BINARIES -ne '1') {
        return ''
    }
    try {
        $result = Invoke-TestProcess $Path $Arguments (Split-Path -Parent $Path)
    } catch {
        Fail 8 "$Label could not be executed: $($_.Exception.Message)" 'Inspect the binary and re-run with a compatible release.'
    }
    if ($result.ExitCode -ne 0) {
        if (-not [string]::IsNullOrEmpty($result.StdErr)) { Write-Err $result.StdErr.Trim() }
        Fail 8 "$Label smoke test failed" 'Inspect the binary/loader error above, then re-run with a compatible release.'
    }
    return $result.StdOut
}

function Get-AppProbe([string]$AppPath) {
    $result = [pscustomobject]@{
        Version = $null
        Help = ''
        VersionSucceeded = $false
    }
    if ($env:TUITUBE_TEST_ROOT -and $env:TUITUBE_TEST_REAL_BINARIES -ne '1') {
        $probe = $env:TUITUBE_TEST_APP_PROBE
        if ([string]::IsNullOrEmpty($probe)) { return $result }
        if (-not [IO.Path]::IsPathRooted($probe) -or -not (Test-Path -LiteralPath $probe -PathType Leaf)) {
            return $result
        }
        $oldErrorActionPreference = $ErrorActionPreference
        try {
            $ErrorActionPreference = 'Continue'
            $helpOutput = & $probe $AppPath '--help' 2>$null
        } catch {
            return $result
        } finally {
            $ErrorActionPreference = $oldErrorActionPreference
        }
        $result.Help = (@($helpOutput | ForEach-Object { [string]$_ }) -join "`n")
        $oldErrorActionPreference = $ErrorActionPreference
        try {
            $ErrorActionPreference = 'Continue'
            $versionOutput = & $probe $AppPath '--version' 2>$null
        } catch {
            return $result
        } finally {
            $ErrorActionPreference = $oldErrorActionPreference
        }
        $result.VersionSucceeded = $true
        $lines = @($versionOutput | ForEach-Object { [string]$_ })
        if ($lines.Count -gt 0) {
            $first = $lines[0].TrimEnd("`r")
            if ($first -match '^TuiTube (.+)$') { $result.Version = $Matches[1] }
        }
        return $result
    }
    try {
        $help = Invoke-TestProcess $AppPath '--help' (Split-Path -Parent $AppPath)
        $result.Help = [string]$help.StdOut
    } catch {
        return $result
    }
    try {
        $version = Invoke-TestProcess $AppPath '--version' (Split-Path -Parent $AppPath)
        if ($version.ExitCode -eq 0) {
            $result.VersionSucceeded = $true
            $first = ([string]$version.StdOut).Trim() -split "`r?`n" | Select-Object -First 1
            if ($first -match '^TuiTube (.+)$') { $result.Version = $Matches[1] }
        }
    } catch {
    }
    return $result
}

function Test-AppVersion([string]$AppPath, [string]$Label, [string]$Recovery) {
    $probe = Get-AppProbe $AppPath
    if ($probe.VersionSucceeded) {
        if ($null -eq $probe.Version) {
            Write-Err "$Label --version output was not 'TuiTube <version>'."
            Fail 8 "$Label reported an invalid version" $Recovery
        }
        if ($probe.Version -ceq $script:ResolvedVersion) {
            Write-Verify "$Label version matches $($script:ResolvedVersion)"
            return $true
        }
        Write-Err "$Label reports 'TuiTube $($probe.Version)', expected 'TuiTube $($script:ResolvedVersion)'."
        Fail 8 "$Label does not match release $($script:ResolvedVersion)" $Recovery
    }
    if ($probe.Help.Contains('--update') -and $probe.Help.Contains('--uninstall')) {
        Write-Check "$Label predates --version; CLI update/uninstall support confirmed"
        return $true
    }
    Write-Err "$Label lacks --version and does not advertise --update/--uninstall."
    Fail 8 "$Label is not a compatible TuiTube build" $Recovery
}

function Test-InstalledMatchesRelease {
    $app = Join-Path $script:InstallDir 'tuitube.exe'
    if (-not (Test-Path -LiteralPath $app -PathType Leaf)) { return $false }
    $probe = Get-AppProbe $app
    if ($probe.VersionSucceeded) {
        if ($probe.Version -ceq $script:ResolvedVersion) { return $true }
        return $false
    }
    return $false
}

function Test-StagedSmoke {
    $testCommand = $env:TUITUBE_TEST_SMOKE_COMMAND
    if (-not [string]::IsNullOrEmpty($testCommand)) {
        if (-not [IO.Path]::IsPathRooted($testCommand)) {
            Usage-Error 'TUITUBE_TEST_SMOKE_COMMAND must be an absolute executable path'
        }
        if ($env:TUITUBE_TEST_SMOKE_INSTALLED_ONLY -eq '1') {
            Write-Verify 'Downloaded TuiTube startup check skipped by test override.'
            return
        }
        try {
            $result = Invoke-TestProcess $testCommand '' $script:StagedApp
        } catch {
            Fail 8 "Staged smoke command could not be executed: $($_.Exception.Message)" 'Inspect the test command and re-run.'
        }
        if ($result.ExitCode -ne 0) {
            Fail 8 'Staged smoke test failed' 'Inspect the binary/loader error, then re-run with a compatible release.'
        }
        Write-Verify 'Checking that the downloaded TuiTube starts: passed.'
        return
    }
    [void](Test-StagedExecutable (Join-Path $script:StagedApp 'tuitube.exe') '--help' 'Staged TuiTube')
    [void](Test-AppVersion (Join-Path $script:StagedApp 'tuitube.exe') 'Staged TuiTube' 'Report the release; the archive binary is not the requested version.')
    Write-Verify 'Checking that the downloaded TuiTube starts: passed.'
}

function Test-InstalledSmoke {
    $testCommand = $env:TUITUBE_TEST_SMOKE_COMMAND
    if (-not [string]::IsNullOrEmpty($testCommand)) {
        if (-not [IO.Path]::IsPathRooted($testCommand)) {
            Usage-Error 'TUITUBE_TEST_SMOKE_COMMAND must be an absolute executable path'
        }
        try {
            $result = Invoke-TestProcess $testCommand '' $script:InstallDir
        } catch {
            Fail 8 "Installed smoke command could not be executed: $($_.Exception.Message)" 'The previous install will be restored; inspect the test command.'
        }
        if ($result.ExitCode -ne 0) {
            Fail 8 'Installed smoke test failed' 'The previous install will be restored; report the release if the binary cannot run.'
        }
        Write-Verify 'Checking that the installed TuiTube starts: passed.'
        return
    }
    [void](Test-StagedExecutable (Join-Path $script:InstallDir 'tuitube.exe') '--help' 'Installed TuiTube')
    [void](Test-AppVersion (Join-Path $script:InstallDir 'tuitube.exe') 'Installed TuiTube' 'The previous install will be restored; report the release if the binary cannot run.')
    Write-Verify 'Checking that the installed TuiTube starts: passed.'
}

function Test-Archive([string]$ZipPath) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    try {
        $archive = [IO.Compression.ZipFile]::OpenRead($ZipPath)
    } catch {
        Fail 7 'Archive is corrupt or unreadable' 'Delete the cached download and re-run; report the release if it persists.'
    }
    try {
        if ($archive.Entries.Count -eq 0) {
            Fail 7 'Archive is empty' 'Report the release; the archive is not usable.'
        }
        $required = @(
            "$($script:ArchiveTop)/tuitube.exe",
            "$($script:ArchiveTop)/tuitube.dll",
            "$($script:ArchiveTop)/tuitube.json"
        )
        if ($script:ArchiveIsBundled) {
            $required += "$($script:ArchiveTop)/mpv.exe"
            $required += "$($script:ArchiveTop)/yt-dlp.exe"
        }
        $seen = @{}
        $tops = @{}
        foreach ($entry in $archive.Entries) {
            $name = $entry.FullName.Replace('\', '/')
            if ([string]::IsNullOrEmpty($name)) { continue }
            if ($name.StartsWith('/') -or $name -match '^[A-Za-z]:') {
                Fail 7 'Archive contains an absolute path' 'Report the release; the installer rejects unsafe archives.'
            }
            $parts = $name.Split('/')
            if ($parts -contains '..') {
                Fail 7 'Archive contains a .. traversal path' 'Report the release; the installer rejects unsafe archives.'
            }
            if ([IO.Path]::IsPathRooted($name)) {
                Fail 7 'Archive contains a rooted path' 'Report the release; the installer rejects unsafe archives.'
            }
            if ($parts[0] -ne $script:ArchiveTop) {
                Fail 7 "Archive has an unexpected top-level directory: $($parts[0])" 'Report the release; the archive layout does not match the installer contract.'
            }
            $tops[$parts[0]] = $true
            $seen[$name] = $true
        }
        if ($tops.Count -ne 1) {
            Fail 7 'Archive has unexpected files outside the top-level directory' 'Report the release; the archive layout does not match the installer contract.'
        }
        $counts = @{}
        foreach ($entry in $archive.Entries) {
            $name = $entry.FullName.Replace('\', '/')
            if ([string]::IsNullOrEmpty($name)) { continue }
            if ($counts.ContainsKey($name)) {
                Fail 7 "Archive contains duplicate entry: $name" 'Report the release; the archive layout does not match the installer contract.'
            }
            $counts[$name] = $true
        }
        foreach ($name in $required) {
            if (-not $seen.ContainsKey($name)) {
                Fail 7 "Archive is missing required entry: $name" 'Report the release; the archive is incomplete.'
            }
        }
    } finally {
        $archive.Dispose()
    }
}

function Expand-ArchiveSafe([string]$ZipPath, [string]$Destination) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($ZipPath)
    try {
        foreach ($entry in $archive.Entries) {
            $relative = $entry.FullName.Replace('\', '/')
            if ([string]::IsNullOrEmpty($relative)) { continue }
            $target = Join-Path $Destination $relative
            $full = [IO.Path]::GetFullPath($target)
            if (-not (Test-PathWithin $full $Destination)) {
                Fail 7 'Archive entry escapes the staging directory' 'Report the release; the installer rejects unsafe archives.'
            }
            if ($relative.EndsWith('/')) {
                if (-not (Test-Path -LiteralPath $full)) {
                    New-Item -ItemType Directory -Path $full -Force | Out-Null
                }
                continue
            }
            $parent = Split-Path -Parent $full
            if (-not (Test-Path -LiteralPath $parent)) {
                New-Item -ItemType Directory -Path $parent -Force | Out-Null
            }
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $full, $true)
        }
    } finally {
        $archive.Dispose()
    }
}

function Prepare-Ytdlp {
    $script:YtdlpManaged = $false
    $script:YtdlpPath = ''
    if ($script:ArchiveIsBundled) {
        $bundled = Join-Path $script:StagedApp 'yt-dlp.exe'
        if ($script:OldManifestOk -and $script:OldManifest.ytdlp_managed -eq $true -and
            -not [string]::IsNullOrEmpty([string]$script:OldManifest.ytdlp_path) -and
            [StringComparer]::OrdinalIgnoreCase.Equals([string]$script:OldManifest.ytdlp_path, $script:YtdlpTarget)) {
            [void](Test-StagedExecutable $bundled '--version' 'Bundled yt-dlp')
            $script:YtdlpPath = $script:YtdlpTarget
            $script:YtdlpManaged = $true
            Write-Verify 'Bundled yt-dlp --version smoke test passed'
            return
        }
        if ((Test-Path -LiteralPath $script:YtdlpTarget -PathType Leaf) -and
            ($script:PreservedFiles -contains 'yt-dlp.exe')) {
            [void](Test-StagedExecutable (Join-Path $script:StagedApp 'yt-dlp.exe') '--version' 'Existing yt-dlp')
            $script:YtdlpPath = $script:YtdlpTarget
            $script:YtdlpManaged = $false
            Write-Check "Using existing yt-dlp at $($script:YtdlpTarget)"
            return
        }
        if (Test-CommandAvailable 'yt-dlp') {
            $script:YtdlpPath = Get-CommandPath 'yt-dlp'
            $script:YtdlpManaged = $false
            Remove-Item -LiteralPath $bundled -Force
            Write-Check "yt-dlp found at $($script:YtdlpPath); skipping managed install"
            return
        }
        [void](Test-StagedExecutable $bundled '--version' 'Bundled yt-dlp')
        $script:YtdlpPath = $script:YtdlpTarget
        $script:YtdlpManaged = $true
        Write-Verify 'Bundled yt-dlp --version smoke test passed'
        return
    }
    if (Test-CommandAvailable 'yt-dlp') {
        $script:YtdlpPath = Get-CommandPath 'yt-dlp'
        $script:YtdlpManaged = $false
        Write-Check "yt-dlp found at $($script:YtdlpPath); skipping managed install"
        return
    }
    if ($script:NoYtdlp) {
        Write-Warn 'yt-dlp is not installed and -NoYtdlp was supplied; downloads/search fallback will be unavailable'
        return
    }
    $urls = Get-YtdlpUrls
    $download = Join-Path $script:TempDir 'yt-dlp.exe'
    $sums = Join-Path $script:TempDir 'SHA2-256SUMS'
    Download-Required "$($urls.Base)/yt-dlp.exe" $download 'yt-dlp'
    Download-Required $urls.Sums $sums 'yt-dlp checksums'
    Verify-Checksum $download $sums 'yt-dlp.exe' 'yt-dlp'
    $script:YtdlpDownload = $download
    $script:YtdlpPath = $script:YtdlpTarget
    $script:YtdlpManaged = $true
}

function Prepare-Staging {
    $parent = Split-Path -Parent $script:InstallDir
    if (-not (Test-Path -LiteralPath $parent)) {
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
    }
    $script:StagingDir = Join-Path $parent ("$(Split-Path -Leaf $script:InstallDir).staging." + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $script:StagingDir | Out-Null
    $script:StagedApp = Join-Path $script:StagingDir $script:ArchiveTop
}

function Copy-PluginSourcesForInstall {
    $script:PluginSourceDir = Join-Path $script:TempDir 'plugin-source'
    if (-not (Test-Path -LiteralPath $script:PluginSourceDir)) {
        New-Item -ItemType Directory -Path $script:PluginSourceDir -Force | Out-Null
    }
    $i = 0
    foreach ($entry in $script:PluginPlan) {
        if ($entry.Skip) { continue }
        # Name files by index: entry.Name is the TARGET leaf (main.dll for the
        # plugin) which need not match the source leaf, so indexed names avoid
        # collisions when two entries share a target-name/source-name overlap.
        $destination = Join-Path $script:PluginSourceDir ("{0:000}-{1}" -f $i, (Split-Path -Leaf $entry.Source))
        $i++
        Copy-Item -LiteralPath $entry.Source -Destination $destination -Force
        $entry.Source = $destination
    }
}

function Preserve-InstallFiles {
    if (-not (Test-Path -LiteralPath $script:InstallDir -PathType Container)) { return }
    foreach ($name in @('tuitube.json', 'yt-dlp', 'yt-dlp.exe')) {
        $source = Join-Path $script:InstallDir $name
        if (Test-Path -LiteralPath $source -PathType Leaf) {
            Copy-Item -LiteralPath $source -Destination (Join-Path $script:StagedApp $name) -Force
            if ($name -ne 'yt-dlp.exe' -or -not ($script:OldManifestOk -and $script:OldManifest.ytdlp_managed -eq $true)) {
                $script:PreservedFiles += $name
            }
            Write-Check "Preserving existing install-dir $name across the upgrade"
        }
    }
    if ((Test-PathWithin $script:CacheDir $script:InstallDir) -and (Test-Path -LiteralPath $script:CacheDir -PathType Container)) {
        Copy-Item -LiteralPath $script:CacheDir -Destination (Join-Path $script:StagedApp 'thumbs') -Recurse -Force
        Write-Check 'Preserving existing thumbnail cache across the upgrade'
    }
}

function Preserve-UnmanagedAppFiles {
    if (-not (Test-Path -LiteralPath $script:InstallDir -PathType Container)) { return }
    if (-not $script:OldManifestOk) {
        $script:KeepAppBackup = [bool]$script:Force
        return
    }
    $owned = @(Get-ManifestArray $script:OldManifest 'managed_files')
    foreach ($file in @(Get-ChildItem -LiteralPath $script:InstallDir -Recurse -File -Force)) {
        $relative = $file.FullName.Substring($script:InstallDir.Length).TrimStart([char[]]@('\', '/'))
        if ($relative -eq '.tuitube-install.json' -or $owned -contains $relative -or
            $script:PreservedFiles -contains $relative -or (Test-PathEqual $file.FullName $script:ShimPath) -or
            (Test-PathWithin $file.FullName $script:CacheDir)) { continue }
        $target = Join-Path $script:StagedApp $relative
        $parent = Split-Path -Parent $target
        $nearest = Get-NearestExistingParent $target
        if ((Test-Path -LiteralPath $target) -or (Test-Path -LiteralPath $nearest -PathType Leaf)) {
            if (-not $script:Force) {
                Fail 9 "Release conflicts with an unmanaged app file: $($file.FullName)" 'Move it aside, or use -Force to keep a recovery copy.'
            }
            $script:KeepAppBackup = $true
            continue
        }
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $target
        $script:PreservedFiles += $relative
    }
}

function Get-PluginRuntimeDllNames([string]$SourceDir) {
    $depsFile = Join-Path $SourceDir 'PLUGIN-DEPS.txt'
    if (Test-Path -LiteralPath $depsFile) {
        if (-not (Test-Path -LiteralPath $depsFile -PathType Leaf)) { throw 'PLUGIN-DEPS.txt must be a file' }
        $names = @([IO.File]::ReadAllLines($depsFile) | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    } else {
        $names = @(Get-ChildItem -LiteralPath $SourceDir -Filter '*.dll' -File |
            Where-Object { $_.Name -ne 'tuitube.dll' } | Select-Object -ExpandProperty Name)
    }
    $seen = @{}
    foreach ($name in $names) {
        if ($name -notmatch '^[^\\/:*?"<>|\x00-\x1f]+\.dll$' -or
            $name -in @('main.dll', 'tuitube.dll') -or $seen.ContainsKey($name) -or
            -not (Test-Path -LiteralPath (Join-Path $SourceDir $name) -PathType Leaf)) {
            throw "Invalid or missing plugin dependency: $name"
        }
        $seen[$name] = $true
    }
    return $names
}

function Get-OwnedPluginPaths {
    if (-not $script:OldManifestOk -or $script:OldManifest.plugin_managed -ne $true) { return }
    foreach ($path in (Get-ManifestArray $script:OldManifest 'plugin_paths')) {
        if (-not [IO.Path]::IsPathRooted($path) -or [IO.Path]::GetExtension($path) -ne '.dll') { continue }
        $parent = Split-Path -Parent (Normalize-Path $path)
        if ((Test-PathEqual $parent $script:PluginDir) -or (Test-PathEqual $parent $script:PluginSubdir)) {
            Normalize-Path $path
        }
    }
}

function Test-InstalledPluginSources {
    if (-not $script:InstallPlugin) { return $true }
    try {
        $managed = @(Get-ManifestArray $script:OldManifest 'managed_files')
        $list = Join-Path $script:InstallDir 'PLUGIN-DEPS.txt'
        if ($managed -notcontains 'PLUGIN-DEPS.txt' -or -not (Test-Path -LiteralPath $list -PathType Leaf)) { return $false }
        $names = @('tuitube.dll') + @(Get-PluginRuntimeDllNames $script:InstallDir)
        foreach ($name in $names) {
            if ($managed -notcontains $name -or -not (Test-Path -LiteralPath (Join-Path $script:InstallDir $name) -PathType Leaf)) { return $false }
        }
        return $true
    } catch { return $false }
}

function Build-PluginPlan([string]$SourceDir) {
    # Populates $script:PluginPlan with entries targeting the mpv script-bundle
    # subdirectory (%APPDATA%\mpv\scripts\tuitube\). tuitube.dll is installed as
    # main.dll so mpv auto-loads exactly one cplugin and never scans the runtime
    # dependency DLLs (mpv treats every flat *.dll in scripts\ as a plugin).
    $script:PluginPlan = @()
    $pluginSource = Join-Path $SourceDir 'tuitube.dll'
    if (-not (Test-Path -LiteralPath $pluginSource -PathType Leaf)) {
        Fail 7 'Staged archive is missing tuitube.dll' 'Report the release; the plugin cannot be installed.'
    }
    $planned = @()
    $planned += [pscustomobject]@{ Source = $pluginSource; Name = 'main.dll'; Runtime = $false }
    try { $runtimeNames = @(Get-PluginRuntimeDllNames $SourceDir) }
    catch { Fail 7 $_.Exception.Message 'Report the release; the plugin dependency inventory is invalid.' }
    $owned = @(Get-OwnedPluginPaths)
    Test-WritableTarget $script:PluginSubdir 'mpv plugin bundle directory'
    foreach ($name in $runtimeNames) {
        $planned += [pscustomobject]@{ Source = (Join-Path $SourceDir $name); Name = $name; Runtime = $true }
    }
    $conflicts = @()
    foreach ($p in $planned) {
        $target = Join-Path $script:PluginSubdir $p.Name
        if (Test-Path -LiteralPath $target -PathType Container) {
            Fail 9 "Plugin target is a directory: $target" 'Move it aside and retry.'
        }
        $entry = [pscustomobject]@{
            Source = $p.Source
            Target = $target
            Name = $p.Name
            Runtime = $p.Runtime
            Exists = (Test-Path -LiteralPath $target -PathType Leaf)
            Skip = $false
            Managed = $false
        }
        if ($entry.Exists) {
            $oldManaged = $owned -contains $target
            $entry.Managed = $oldManaged
            $srcHash = Get-Sha256FileHash $entry.Source
            $dstHash = Get-Sha256FileHash $target
            if ($srcHash -eq $dstHash) {
                $entry.Skip = $true
                if ($oldManaged) {
                    $script:PluginManaged = $true
                    $script:PluginPaths += $target
                }
                $script:PluginPlan += $entry
                continue
            }
            if (-not $oldManaged -and -not $script:Force) {
                $conflicts += $target
            }
        }
        $script:PluginPlan += $entry
    }
    if ($conflicts.Count -gt 0) {
        Write-Err 'Conflicting plugin/runtime files already exist:'
        foreach ($c in $conflicts) { Write-Err "  $c" }
        Fail 9 'Plugin target files already exist with different content' 'Re-run with -Force to back up the conflicting files and replace them.'
    }
    foreach ($entry in $script:PluginPlan) {
        if (-not $entry.Skip) {
            $script:PluginManaged = $true
            $script:PluginPaths += $entry.Target
        }
    }
    $script:PluginPaths = @($script:PluginPaths | Sort-Object -Unique)
}

function Retire-PluginFiles {
    $owned = @(Get-OwnedPluginPaths)
    $targets = @($script:PluginPlan | ForEach-Object { $_.Target })
    $flat = Join-Path $script:PluginDir 'tuitube.dll'
    foreach ($path in @(($owned + @($flat)) | Sort-Object -Unique)) {
        if ($targets -contains $path -or -not (Test-Path -LiteralPath $path -PathType Leaf)) { continue }
        $backup = "$path.bak.$([Guid]::NewGuid().ToString('N'))"
        try { Move-Item -LiteralPath $path -Destination $backup }
        catch { Fail 9 "Could not retire mpv plugin file: $path" 'Close mpv and retry the installer.' }
        $script:PluginBackups += [pscustomobject]@{ Original = $path; Backup = $backup; Managed = ($owned -contains $path) }
        if ($owned -notcontains $path) {
            $script:PluginForceBackups += $backup
            Write-Warn "Previous flat plugin preserved at $backup"
        }
    }
}

function Prepare-Plugin {
    $script:PluginManaged = $false
    $script:PluginPaths = @()
    $script:PluginPlan = @()
    if (-not $script:InstallPlugin) { return }
    $mpvAvailable = Test-CommandAvailable 'mpv'
    if (-not $mpvAvailable -and $script:ArchiveIsBundled) {
        $mpvAvailable = Test-Path -LiteralPath (Join-Path $script:StagedApp 'mpv.exe') -PathType Leaf
    }
    if (-not $mpvAvailable -and -not $script:MpvPending) {
        Fail 4 'mpv is required before installing the TuiTube plugin' 'Install mpv or re-run with -InstallMpv -Yes, then re-run the installer.'
    }
    Build-PluginPlan $script:StagedApp
}

function Install-AppSwap {
    $script:MutationStarted = $true
    $shimInsideInstall = Test-PathWithin $script:BinDir $script:InstallDir
    if ($shimInsideInstall -and (Test-Path -LiteralPath $script:ShimPath -PathType Leaf)) {
        $script:ShimBackupPath = Join-Path $script:TempDir 'tuitube.cmd.previous'
        Copy-Item -LiteralPath $script:ShimPath -Destination $script:ShimBackupPath -Force
        $script:ShimExisted = $true
    }
    if (Test-Path -LiteralPath $script:InstallDir -PathType Container) {
        $base = $script:InstallDir + '.bak.' + (Get-Date -Format 'yyyyMMddHHmmss')
        $script:BackupDir = $base
        $i = 1
        while (Test-Path -LiteralPath $script:BackupDir) {
            $script:BackupDir = "$base.$i"
            $i++
        }
        Move-Item -LiteralPath $script:InstallDir -Destination $script:BackupDir
        $script:AppBackedUp = $true
        Write-Install "Backed up existing install to $($script:BackupDir)"
    }
    Move-Item -LiteralPath $script:StagedApp -Destination $script:InstallDir
    $script:AppSwapped = $true
    if ($shimInsideInstall -and $script:ShimExisted -and $script:ShimBackupPath -and (Test-Path -LiteralPath $script:ShimBackupPath)) {
        $shimDir = Split-Path -Parent $script:ShimPath
        if (-not (Test-Path -LiteralPath $shimDir)) {
            New-Item -ItemType Directory -Path $shimDir -Force | Out-Null
        }
        Copy-Item -LiteralPath $script:ShimBackupPath -Destination $script:ShimPath -Force
    }
    Write-Install "Installing application files at $($script:InstallDir)"
}

function Install-YtdlpRefresh {
    if (-not $script:YtdlpRefresh) { return }
    if (-not $script:AppSwapped) {
        if (Test-Path -LiteralPath $script:YtdlpTarget -PathType Leaf) {
            $script:YtdlpReplacedBackup = Join-Path $script:TempDir 'yt-dlp.previous'
            Copy-Item -LiteralPath $script:YtdlpTarget -Destination $script:YtdlpReplacedBackup
            $script:YtdlpReplaced = $true
        } else {
            $script:YtdlpNewInstalled = $true
        }
    }
    Copy-Item -LiteralPath $script:YtdlpRefresh -Destination $script:YtdlpTarget -Force
    [void](Test-StagedExecutable $script:YtdlpTarget '--version' 'Updated yt-dlp')
    Write-Install "yt-dlp updated at $($script:YtdlpTarget)"
}

function Install-PreparedYtdlp {
    if (-not $script:YtdlpManaged) { return }
    if ($script:ArchiveIsBundled) {
        $installedYtdlp = Join-Path $script:InstallDir 'yt-dlp.exe'
        if (Test-Path -LiteralPath $installedYtdlp -PathType Leaf) {
            [void](Test-StagedExecutable $installedYtdlp '--version' 'Installed yt-dlp')
            Write-Verify 'Installed yt-dlp --version smoke test passed'
        }
        return
    }
    if (Test-Path -LiteralPath $script:YtdlpTarget -PathType Leaf) {
        [void](Test-StagedExecutable $script:YtdlpTarget '--version' 'Existing yt-dlp')
        $script:YtdlpManaged = $false
        return
    }
    $temp = Join-Path $script:InstallDir ('.yt-dlp.download.' + $PID)
    if (Test-Path -LiteralPath $script:YtdlpTarget -PathType Leaf) {
        $script:YtdlpReplacedBackup = Join-Path $script:TempDir 'yt-dlp.previous'
        Copy-Item -LiteralPath $script:YtdlpTarget -Destination $script:YtdlpReplacedBackup -Force
        $script:YtdlpReplaced = $true
    }
    Copy-Item -LiteralPath $script:YtdlpDownload -Destination $temp -Force
    Move-Item -LiteralPath $temp -Destination $script:YtdlpTarget
    $script:YtdlpNewInstalled = $true
    [void](Test-StagedExecutable $script:YtdlpTarget '--version' 'Downloaded yt-dlp')
    Write-Install "yt-dlp installed at $($script:YtdlpTarget)"
}

function Install-StagedIcon {
    if (-not $script:IconAvailable) { return }
    $target = Join-Path $script:InstallDir 'tuitube.ico'
    if (-not (Test-Path -LiteralPath $target -PathType Leaf)) {
        Write-Warn "Desktop icon missing after app swap: $target"
        $script:IconAvailable = $false
        return
    }
    if ($script:OldManifestOk -and $null -ne $script:OldManifest -and
        $script:OldManifest.icon_managed -eq $true -and
        -not [string]::IsNullOrEmpty([string]$script:OldManifest.icon_sha256)) {
        $newHash = (Get-Sha256FileHash $target).ToLowerInvariant()
        if ($newHash -ne [string]$script:OldManifest.icon_sha256) {
            Write-Install "Desktop icon updated at $target"
            return
        }
    }
    Write-Check "Desktop icon already up to date: $target"
}

function Write-Shim {
    $content = '"' + (Join-Path $script:InstallDir 'tuitube.exe') + '" %*'
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    if (Test-Path -LiteralPath $script:ShimPath -PathType Leaf) {
        $existing = [IO.File]::ReadAllText($script:ShimPath)
        if ($existing -ceq $content) {
            Write-Check "PATH shim already points to $($script:InstallDir)\tuitube.exe"
            return
        }
        $script:ShimExisted = $true
        if (-not $script:ShimBackupPath) {
            $script:ShimBackupPath = Join-Path $script:TempDir 'tuitube.cmd.previous'
        }
        Copy-Item -LiteralPath $script:ShimPath -Destination $script:ShimBackupPath -Force
    }
    if (-not (Test-Path -LiteralPath $script:BinDir)) {
        New-Item -ItemType Directory -Path $script:BinDir -Force | Out-Null
    }
    $tmp = Join-Path $script:BinDir ('.tuitube.cmd.' + $PID)
    [IO.File]::WriteAllText($tmp, $content, $utf8)
    Move-Item -LiteralPath $tmp -Destination $script:ShimPath -Force
    $script:ShimChanged = $true
    Write-Install "Creating the tuitube command at $($script:ShimPath)"
}

function Verify-Shim {
    if (-not (Test-Path -LiteralPath $script:ShimPath -PathType Leaf)) {
        Fail 4 "PATH shim is missing: $($script:ShimPath)" 'Re-run the installer or create the shim manually.'
    }
    $expected = '"' + (Join-Path $script:InstallDir 'tuitube.exe') + '" %*'
    $actual = [IO.File]::ReadAllText($script:ShimPath)
    if ($actual -cne $expected) {
        Fail 4 "PATH shim has unexpected content: $($script:ShimPath)" 'Remove the shim and re-run the installer.'
    }
    $raw = Get-UserPathRaw
    if (-not (Test-PathEntryPresent $raw $script:BinDir)) {
        Fail 4 "PATH entry is missing: $($script:BinDir)" 'Re-run the installer or add the directory to the user PATH.'
    }
}

function Write-LauncherEntry {
    $target = Join-Path $script:InstallDir 'tuitube.exe'
    if (-not (Test-Path -LiteralPath $target -PathType Leaf)) {
        Write-Warn "Cannot create Start Menu shortcut; missing executable: $target"
        Preserve-LauncherOwnership
        return
    }
    if ((Test-Path -LiteralPath $script:LauncherPath) -and -not (Test-Path -LiteralPath $script:LauncherPath -PathType Leaf)) {
        Write-Warn "Start Menu shortcut path is not a regular file: $($script:LauncherPath)"
        Preserve-LauncherOwnership
        return
    }
    if (Test-Path -LiteralPath $script:LauncherPath -PathType Leaf) {
        $existingTarget = $null
        $existingWorkDir = $null
        $existingIcon = $null
        $readShell = $null
        $readShortcut = $null
        $readOk = $false
        try {
            $readShell = New-Object -ComObject WScript.Shell
            $readShortcut = $readShell.CreateShortcut($script:LauncherPath)
            $existingTarget = $readShortcut.TargetPath
            $existingWorkDir = $readShortcut.WorkingDirectory
            $existingIcon = $readShortcut.IconLocation
            $readOk = $true
        } catch {
            $readOk = $false
        } finally {
            try { if ($null -ne $readShortcut) { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($readShortcut) } } catch { }
            try { if ($null -ne $readShell) { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($readShell) } } catch { }
        }
        $expectedIcon = if ($script:IconAvailable) { (Join-Path $script:InstallDir 'tuitube.ico') + ',0' } else { "$target,0" }
        if ($readOk -and
            [StringComparer]::OrdinalIgnoreCase.Equals([string]$existingTarget, $target) -and
            [StringComparer]::OrdinalIgnoreCase.Equals([string]$existingWorkDir, $script:InstallDir) -and
            [StringComparer]::OrdinalIgnoreCase.Equals([string]$existingIcon, $expectedIcon)) {
            $script:LauncherManaged = $true
            $script:LauncherWritten = $true
            Write-Check "Start Menu shortcut already up to date: $($script:LauncherPath)"
            return
        }
        $script:LauncherBackupPath = Join-Path $script:TempDir 'tuitube.lnk.previous'
        try {
            Copy-Item -LiteralPath $script:LauncherPath -Destination $script:LauncherBackupPath -Force
            $script:LauncherExisted = $true
        } catch {
            Write-Warn "Could not back up existing Start Menu shortcut: $($script:LauncherPath)"
        }
    }
    if (-not (Test-Path -LiteralPath $script:LauncherDir)) {
        try {
            New-Item -ItemType Directory -Path $script:LauncherDir -Force | Out-Null
        } catch {
            Write-Warn "Could not create Start Menu directory: $($script:LauncherDir)"
            Preserve-LauncherOwnership
            return
        }
    }
    $shell = $null
    $shortcut = $null
    try {
        $shell = New-Object -ComObject WScript.Shell
        $shortcut = $shell.CreateShortcut($script:LauncherPath)
        $shortcut.TargetPath = $target
        $shortcut.WorkingDirectory = $script:InstallDir
        $shortcut.Description = 'TuiTube - Lightweight native YouTube client'
        if ($script:IconAvailable) {
            $shortcut.IconLocation = (Join-Path $script:InstallDir 'tuitube.ico') + ',0'
        } else {
            $shortcut.IconLocation = "$target,0"
        }
        $shortcut.Save()
    } catch {
        if (Test-Path -LiteralPath $script:LauncherPath) {
            try { Remove-Item -LiteralPath $script:LauncherPath -Force } catch { }
        }
        Write-Warn "Could not create Start Menu shortcut: $($_.Exception.Message)"
        Preserve-LauncherOwnership
        return
    } finally {
        try { if ($null -ne $shortcut) { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shortcut) } } catch { }
        try { if ($null -ne $shell) { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shell) } } catch { }
    }
    $script:LauncherChanged = $true
    $script:LauncherManaged = $true
    $script:LauncherWritten = $true
    Write-Install "Start Menu shortcut created at $($script:LauncherPath)"
}

function Preserve-LauncherOwnership {
    if ($script:LauncherWritten) { return }
    if ($script:OldManifestOk -and $null -ne $script:OldManifest -and
        $script:OldManifest.launcher_managed -eq $true -and
        -not [string]::IsNullOrEmpty([string]$script:OldManifest.launcher_path)) {
        $script:LauncherManaged = $true
        $script:LauncherPath = [string]$script:OldManifest.launcher_path
        Write-Check "Preserving managed Start Menu shortcut: $($script:LauncherPath)"
    }
}

function Test-LauncherEntry {
    if (-not $script:LauncherWritten) { return }
    $target = Join-Path $script:InstallDir 'tuitube.exe'
    $shell = $null
    $shortcut = $null
    try {
        $shell = New-Object -ComObject WScript.Shell
        $shortcut = $shell.CreateShortcut($script:LauncherPath)
        if (-not [StringComparer]::OrdinalIgnoreCase.Equals([string]$shortcut.TargetPath, $target)) {
            Write-Warn "Start Menu shortcut target mismatch: $($script:LauncherPath)"
        }
        if ($script:IconAvailable) {
            $expectedIcon = (Join-Path $script:InstallDir 'tuitube.ico') + ',0'
            if (-not [StringComparer]::OrdinalIgnoreCase.Equals([string]$shortcut.IconLocation, $expectedIcon)) {
                Write-Warn "Start Menu shortcut icon mismatch: $($script:LauncherPath)"
            }
        }
    } catch {
        Write-Warn "Start Menu shortcut verification failed: $($_.Exception.Message)"
    } finally {
        try { if ($null -ne $shortcut) { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shortcut) } } catch { }
        try { if ($null -ne $shell) { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shell) } } catch { }
    }
}

function Install-PluginFiles {
    if (-not $script:InstallPlugin) { return }
    if ($script:PluginPlan.Count -eq 0) {
        Fail 9 'Plugin installation plan is empty' 'Re-run the installer; the archive may be incomplete.'
    }
    if (-not (Test-Path -LiteralPath $script:PluginSubdir)) {
        New-Item -ItemType Directory -Path $script:PluginSubdir -Force | Out-Null
        $script:PluginSubdirCreated = $true
    }
    foreach ($entry in $script:PluginPlan) {
        if ($entry.Skip) { continue }
        if ($entry.Exists) {
            $backup = $entry.Target + '.bak.' + [Guid]::NewGuid().ToString('N')
            try { Move-Item -LiteralPath $entry.Target -Destination $backup }
            catch { Fail 9 "Could not replace mpv plugin file: $($entry.Target)" 'Close mpv and retry the installer.' }
            $script:PluginBackups += [pscustomobject]@{ Original = $entry.Target; Backup = $backup; Managed = $entry.Managed }
            if (-not $entry.Managed) {
                $script:PluginForceBackups += $backup
            }
        }
        $script:PluginNewFiles += $entry.Target
        Copy-Item -LiteralPath $entry.Source -Destination $entry.Target -Force
        Write-Install "mpv plugin file installed: $($entry.Target)"
    }
    foreach ($backup in $script:PluginForceBackups) {
        Write-Install "Previous plugin file kept at $backup"
    }
}

function Rollback {
    if ($script:RollbackDone) { return $true }
    $script:RollbackDone = $true
    if (-not $script:MutationStarted) { return $true }
    Write-Rollback 'Restoring previous app and PATH state'
    $ok = $true
    if ($script:PathChanged) {
        try {
            Set-UserPathRaw $script:PathOldRaw
            Send-EnvironmentChange
        } catch {
            $ok = $false
        }
    }
    if ($script:ShimChanged) {
        try {
            if (Test-Path -LiteralPath $script:ShimPath) {
                Remove-Item -LiteralPath $script:ShimPath -Force
            }
        } catch {
            $ok = $false
        }
    }
    if ($script:LauncherChanged) {
        try {
            if ($script:LauncherExisted -and $script:LauncherBackupPath -and (Test-Path -LiteralPath $script:LauncherBackupPath -PathType Leaf)) {
                if (-not (Test-Path -LiteralPath $script:LauncherDir)) {
                    New-Item -ItemType Directory -Path $script:LauncherDir -Force | Out-Null
                }
                Copy-Item -LiteralPath $script:LauncherBackupPath -Destination $script:LauncherPath -Force
            } elseif (Test-Path -LiteralPath $script:LauncherPath) {
                Remove-Item -LiteralPath $script:LauncherPath -Force
            }
        } catch {
            $ok = $false
        }
    }
    if ($script:InstallPlugin) {
        foreach ($item in $script:PluginBackups) {
            try {
                if (Test-Path -LiteralPath $item.Backup) {
                    Copy-Item -LiteralPath $item.Backup -Destination $item.Original -Force
                    Remove-Item -LiteralPath $item.Backup -Force
                }
            } catch {
                $ok = $false
            }
        }
        foreach ($file in $script:PluginNewFiles) {
            $hadBackup = $false
            foreach ($item in $script:PluginBackups) {
                if (Test-PathEqual $item.Original $file) { $hadBackup = $true; break }
            }
            if (-not $hadBackup) {
                try {
                    if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file -Force }
                } catch {
                    $ok = $false
                }
            }
        }
    }
    if ($script:PluginSubdirCreated -and (Test-Path -LiteralPath $script:PluginSubdir -PathType Container)) {
        try {
            if (-not @(Get-ChildItem -LiteralPath $script:PluginSubdir -Force)) {
                Remove-Item -LiteralPath $script:PluginSubdir
            }
        } catch { $ok = $false }
    }
    if ($script:YtdlpNewInstalled -and (Test-Path -LiteralPath $script:YtdlpTarget)) {
        try { Remove-Item -LiteralPath $script:YtdlpTarget -Force } catch { $ok = $false }
    }
    if ($script:YtdlpReplaced -and $script:YtdlpReplacedBackup -and (Test-Path -LiteralPath $script:YtdlpReplacedBackup)) {
        try { Copy-Item -LiteralPath $script:YtdlpReplacedBackup -Destination $script:YtdlpTarget -Force } catch { $ok = $false }
    }
    if ($script:AppSwapped -and (Test-Path -LiteralPath $script:InstallDir)) {
        try { Remove-Item -LiteralPath $script:InstallDir -Recurse -Force } catch { $ok = $false }
    }
    if ($script:AppBackedUp -and $script:BackupDir -and (Test-Path -LiteralPath $script:BackupDir)) {
        try { Move-Item -LiteralPath $script:BackupDir -Destination $script:InstallDir } catch { $ok = $false }
    }
    if ($script:ShimChanged -and $script:ShimExisted -and $script:ShimBackupPath -and (Test-Path -LiteralPath $script:ShimBackupPath)) {
        try {
            $shimDir = Split-Path -Parent $script:ShimPath
            if (-not (Test-Path -LiteralPath $shimDir)) {
                New-Item -ItemType Directory -Path $shimDir -Force | Out-Null
            }
            Copy-Item -LiteralPath $script:ShimBackupPath -Destination $script:ShimPath -Force
        } catch {
            $ok = $false
        }
    }
    if (-not $ok) {
        $script:RollbackIncomplete = $true
        Write-Err "Recovery files: $($script:TempDir)"
        Write-Err 'Automatic rollback was incomplete. Manual recovery may be required.'
        if ($script:BackupDir) { Write-Err "Previous app backup: $($script:BackupDir)" }
        foreach ($item in $script:PluginBackups) { Write-Err "Previous plugin backup: $($item.Backup)" }
        return $false
    }
    Write-Rollback 'Previous app and PATH state restored'
    return $true
}

function Cleanup {
    if ($script:Cleaned) { return }
    $script:Cleaned = $true
    $status = $script:ExitCode
    if (-not $script:InstallSuccess -and $script:MutationStarted) {
        if (-not (Rollback)) { $status = 9 }
    }
    if (-not $script:InstallSuccess -and $script:MpvInstalledByInstaller) {
        Write-Warn 'mpv was installed as a system package; the installer will not remove it.'
    }
    if (-not $script:InstallSuccess -and $script:FfmpegInstalledByInstaller) {
        Write-Warn 'ffmpeg was installed as a system package; the installer will not remove it.'
    }
    if ($script:StagingDir -and (Test-Path -LiteralPath $script:StagingDir)) {
        try { Remove-Item -LiteralPath $script:StagingDir -Recurse -Force } catch { }
    }
    if (-not $script:RollbackIncomplete -and $script:TempDir -and (Test-Path -LiteralPath $script:TempDir)) {
        try { Remove-Item -LiteralPath $script:TempDir -Recurse -Force } catch { }
    }
    # Remove the now-empty test tmp parent so cancelled/failed runs leave nothing
    # behind. (-Force without -Recurse only removes empty directories; a non-empty
    # tmp parent errors and is left untouched.)
    if ($script:TestRoot) {
        $tmpParent = Join-Path $script:TestRoot 'tmp'
        if ((Test-Path -LiteralPath $tmpParent -PathType Container) -and
            -not @(Get-ChildItem -LiteralPath $tmpParent -Force -ErrorAction SilentlyContinue)) {
            try { Remove-Item -LiteralPath $tmpParent -Force } catch { }
        }
    }
    Close-PromptReader
    $script:ExitCode = $status
}

function Write-Manifest {
    $managed = @($script:ManagedAppFiles)
    if ((Test-PathWithin $script:ShimPath $script:InstallDir) -and
        (Test-Path -LiteralPath $script:ShimPath -PathType Leaf)) {
        $managed += $script:ShimPath.Substring($script:InstallDir.Length).TrimStart([char[]]@('\', '/'))
    }
    if ($script:YtdlpManaged) { $managed += 'yt-dlp.exe' }
    $managedDllNames = @($script:ManagedRuntimeDlls)
    $ownsIcon = $script:IconAvailable -and $managed -contains 'tuitube.ico' -and $script:PreservedFiles -notcontains 'tuitube.ico'
    $now = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    $obj = [ordered]@{
        schema_version = 1
        version = $script:ResolvedVersion
        platform = 'windows-x64'
        installed_at = $now
        install_dir = $script:InstallDir
        bin_dir = $script:BinDir
        shim_path = $script:ShimPath
        path_entry_added = [bool]$script:PathEntryAdded
        ytdlp_managed = [bool]$script:YtdlpManaged
        ytdlp_path = [string]$script:YtdlpPath
        plugin_managed = [bool]$script:PluginManaged
        plugin_paths = @($script:PluginPaths)
        launcher_managed = [bool]$script:LauncherManaged
        launcher_path = $(if ($script:LauncherManaged) { [string]$script:LauncherPath } else { '' })
        icon_managed = [bool]$ownsIcon
        icon_path = $(if ($ownsIcon) { [string]$script:IconPath } else { '' })
        icon_sha256 = $(if ($ownsIcon -and (Test-Path -LiteralPath $script:IconPath -PathType Leaf)) { (Get-Sha256FileHash $script:IconPath).ToLowerInvariant() } else { '' })
        managed_runtime_dlls = @($managedDllNames | Sort-Object -Unique)
        managed_files = @($managed | Where-Object { $_ -and $script:PreservedFiles -notcontains $_ } | Sort-Object -Unique)
        preserved_files = @($script:PreservedFiles)
    }
    $json = ConvertTo-Json -InputObject $obj -Depth 8
    $tmp = Join-Path $script:InstallDir ('.tuitube-install.json.tmp.' + [Guid]::NewGuid().ToString('N'))
    try {
        [IO.File]::WriteAllText($tmp, $json, (New-Object System.Text.UTF8Encoding($false)))
        if (Test-Path -LiteralPath $script:ManifestPath -PathType Leaf) {
            [IO.File]::Replace($tmp, $script:ManifestPath, [NullString]::Value)
        } else {
            [IO.File]::Move($tmp, $script:ManifestPath)
        }
    } finally {
        if (Test-Path -LiteralPath $tmp -PathType Leaf) {
            Remove-Item -LiteralPath $tmp -ErrorAction SilentlyContinue
        }
    }
    Write-Install "Saving installation details to $($script:ManifestPath)"
}

function Complete-Install {
    $script:InstallSuccess = $true
    if ($script:KeepAppBackup -and $script:AppBackedUp) {
        Write-Install "Previous app files kept at $($script:BackupDir)"
    } elseif ($script:AppBackedUp -and (Test-Path -LiteralPath $script:BackupDir)) {
        try { Remove-Item -LiteralPath $script:BackupDir -Recurse -Force } catch { Write-Warn "Could not remove backup: $($script:BackupDir)" }
    }
    foreach ($backup in $script:PluginBackups) {
        if (-not ($script:PluginForceBackups -contains $backup.Backup) -and (Test-Path -LiteralPath $backup.Backup)) {
            try { Remove-Item -LiteralPath $backup.Backup -Force } catch { Write-Warn "Could not remove plugin backup: $($backup.Backup)" }
        }
    }
    if ($script:YtdlpManaged) {
        Write-Install "TuiTube download helper (yt-dlp): $($script:YtdlpPath)"
    } elseif (-not [string]::IsNullOrEmpty($script:YtdlpPath)) {
        Write-Install "Using existing yt-dlp: $($script:YtdlpPath)"
    }
    if ($script:PluginManaged) {
        Write-Install "TuiTube plugin files for mpv: $($script:PluginPaths.Count)"
    }
    if ($script:MpvInstalledByInstaller) {
        Write-Warn 'mpv was installed as a system package; the installer will not remove it.'
    }
    if ($script:FfmpegInstalledByInstaller) {
        Write-Warn 'ffmpeg was installed as a system package; the installer will not remove it.'
    }
    if (-not (Test-CommandAvailable 'ffmpeg')) {
        Write-Warn 'ffmpeg is not installed; downloads may be lower quality. Install ffmpeg to enable higher-quality downloads.'
    }
    Install-DenoPackage
    Show-InstallSuccess
}

function Invoke-Uninstall {
    $manifestPath = Join-Path $script:InstallDir '.tuitube-install.json'
    if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
        if ((Test-Path -LiteralPath $script:InstallDir) -or (Test-Path -LiteralPath $script:ShimPath)) {
            Write-Err "Install manifest is missing: $manifestPath"
            Write-ManualCleanup
            Fail 9 'Cannot uninstall without an ownership manifest' 'Remove only paths you recognize; user data must be preserved.'
        }
        Write-Check "TuiTube is not installed under $($script:InstallDir)"
        return
    }
    $manifest = Read-Manifest $manifestPath
    if ($null -eq $manifest) {
        Write-Err "Install manifest is corrupt or does not match $($script:InstallDir)"
        Write-ManualCleanup
        Fail 9 'Refusing destructive uninstall with a corrupt manifest' 'Remove only paths you recognize; user data must be preserved.'
    }
    $script:OldManifest = $manifest
    $script:OldManifestOk = $true
    Apply-ManifestBinDir $manifest
    Write-Check "Uninstalling TuiTube $($manifest.version)"

    $ytdlp = [string]$manifest.ytdlp_path
    if ($manifest.ytdlp_managed -eq $true -and -not [string]::IsNullOrEmpty($ytdlp)) {
        if ((Test-PathWithin $ytdlp $script:ConfigDir) -or (Test-PathWithin $ytdlp $script:InstallDir)) {
            if (Test-Path -LiteralPath $ytdlp -PathType Leaf) {
                Remove-Item -LiteralPath $ytdlp -Force
                Write-Install "Removed managed yt-dlp: $ytdlp"
            }
        } else {
            Write-Warn "Leaving yt-dlp outside managed paths: $ytdlp"
        }
    }

    if ($manifest.plugin_managed -eq $true) {
        foreach ($plugin in (Get-ManifestArray $manifest 'plugin_paths')) {
            if (-not (Test-PathWithin $plugin $script:PluginDir)) {
                Write-Warn "Leaving plugin outside the managed plugin directory: $plugin"
                continue
            }
            if (Test-Path -LiteralPath $plugin) {
                Remove-Item -LiteralPath $plugin -Force
                Write-Install "Removed managed mpv plugin file: $plugin"
            }
        }
        # Remove the script-bundle subdirectory when nothing is left in it.
        # A non-empty subdir (unmanaged user files) is never recursive-deleted.
        if ((Test-Path -LiteralPath $script:PluginSubdir -PathType Container) -and
            -not @(Get-ChildItem -LiteralPath $script:PluginSubdir -Force -ErrorAction SilentlyContinue)) {
            try {
                Remove-Item -LiteralPath $script:PluginSubdir -Force
                Write-Install "Removed empty mpv plugin directory: $($script:PluginSubdir)"
            } catch { }
        }
    }

    if (Test-Path -LiteralPath $script:InstallDir -PathType Container) {
        $managedFiles = Get-ManifestArray $manifest 'managed_files'
        $unmanaged = $false
        if ($managedFiles.Count -eq 0) {
            $unmanaged = $true
        } else {
            foreach ($item in @(Get-ChildItem -LiteralPath $script:InstallDir -Recurse -Force -ErrorAction SilentlyContinue)) {
                if ($item.PSIsContainer) { continue }
                if (Test-PathWithin $item.FullName $script:CacheDir) { continue }
                $relative = $item.FullName.Substring($script:InstallDir.Length).TrimStart([char[]]@('\', '/'))
                if ($relative -eq '.tuitube-install.json') { continue }
                if (-not ($managedFiles -contains $relative)) {
                    $unmanaged = $true
                    break
                }
            }
        }
        if ($unmanaged) {
            $preserved = $script:InstallDir + '.preserved.' + (Get-Date -Format 'yyyyMMddHHmmss')
            $i = 1
            while (Test-Path -LiteralPath $preserved) {
                $preserved = $script:InstallDir + '.preserved.' + (Get-Date -Format 'yyyyMMddHHmmss') + ".$i"
                $i++
            }
            Move-Item -LiteralPath $script:InstallDir -Destination $preserved
            Write-Install "Preserved install directory with unmanaged files: $preserved"
        } else {
            $savedCache = $null
            if ((Test-PathWithin $script:CacheDir $script:InstallDir) -and (Test-Path -LiteralPath $script:CacheDir -PathType Container)) {
                $savedCache = Join-Path (Split-Path -Parent $script:InstallDir) ('.tuitube-thumbs.preserved.' + $PID)
                Move-Item -LiteralPath $script:CacheDir -Destination $savedCache
            }
            Remove-Item -LiteralPath $script:InstallDir -Recurse -Force
            if ($savedCache -and (Test-Path -LiteralPath $savedCache -PathType Container)) {
                $cacheParent = Split-Path -Parent $script:CacheDir
                if (-not (Test-Path -LiteralPath $cacheParent)) {
                    New-Item -ItemType Directory -Path $cacheParent -Force | Out-Null
                }
                Move-Item -LiteralPath $savedCache -Destination $script:CacheDir
            }
            Write-Install "Removed managed install directory: $($script:InstallDir)"
        }
    } else {
        Write-Check "Install directory already absent: $($script:InstallDir)"
    }

    if (Test-Path -LiteralPath $script:ShimPath -PathType Leaf) {
        $expected = '"' + (Join-Path $script:InstallDir 'tuitube.exe') + '" %*'
        $actual = [IO.File]::ReadAllText($script:ShimPath)
        if ($actual -ceq $expected) {
            Remove-Item -LiteralPath $script:ShimPath -Force
            Write-Install "Removed managed PATH shim: $($script:ShimPath)"
        } else {
            Write-Warn "Leaving unrelated PATH shim: $($script:ShimPath)"
        }
    }

    if ($manifest.path_entry_added -eq $true) {
        if (Remove-UserPathEntry $script:BinDir) {
            Send-EnvironmentChange
            Write-Install "Removed managed user PATH entry: $($script:BinDir)"
        }
    }

    if ($manifest.launcher_managed -eq $true) {
        $lp = [string]$manifest.launcher_path
        if ([string]::IsNullOrEmpty($lp)) { $lp = $script:LauncherPath }
        if (-not (Test-PathWithin $lp $script:LauncherDir) -and -not [StringComparer]::OrdinalIgnoreCase.Equals($lp, $script:LauncherPath)) {
            Write-Warn "Leaving Start Menu shortcut outside the managed directory: $lp"
        } elseif (-not (Test-Path -LiteralPath $lp -PathType Leaf)) {
            Write-Check "Start Menu shortcut already absent: $lp"
        } else {
            $expectedTarget = Join-Path $script:InstallDir 'tuitube.exe'
            $removeShortcut = $false
            $shell = $null
            $shortcut = $null
            try {
                $shell = New-Object -ComObject WScript.Shell
                $shortcut = $shell.CreateShortcut($lp)
                if ([StringComparer]::OrdinalIgnoreCase.Equals([string]$shortcut.TargetPath, $expectedTarget)) {
                    $removeShortcut = $true
                } else {
                    Write-Warn "Leaving modified Start Menu shortcut: $lp"
                }
            } catch {
                Write-Warn "Leaving Start Menu shortcut (could not verify target): $lp"
            } finally {
                try { if ($null -ne $shortcut) { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shortcut) } } catch { }
                try { if ($null -ne $shell) { [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shell) } } catch { }
            }
            if ($removeShortcut) {
                Remove-Item -LiteralPath $lp -Force
                Write-Install "Removed managed Start Menu shortcut: $lp"
            }
        }
    }
    if ($manifest.icon_managed -eq $true) {
        $ip = [string]$manifest.icon_path
        if ([string]::IsNullOrEmpty($ip)) { $ip = $script:IconPath }
        if (-not [StringComparer]::OrdinalIgnoreCase.Equals($ip, $script:IconPath)) {
            Write-Warn "Leaving desktop icon outside the managed directory: $ip"
        } elseif (-not (Test-Path -LiteralPath $ip -PathType Leaf)) {
            Write-Check "Desktop icon already absent: $ip"
        } else {
            $actualHash = (Get-Sha256FileHash $ip).ToLowerInvariant()
            if (-not [string]::IsNullOrEmpty([string]$manifest.icon_sha256) -and
                $actualHash -eq [string]$manifest.icon_sha256) {
                Remove-Item -LiteralPath $ip -Force
                Write-Install "Removed managed desktop icon: $ip"
            } else {
                Write-Warn "Leaving modified desktop icon: $ip"
            }
        }
    }
    Write-Install 'Uninstall complete. User config/state and downloads were preserved.'
}

function Write-ManualCleanup {
    Write-Err "Managed app directory: $($script:InstallDir)"
    Write-Err "PATH shim: $($script:ShimPath)"
    Write-Err "Start Menu shortcut: $($script:LauncherPath)"
    Write-Err "Installer yt-dlp path: $($script:YtdlpTarget)"
    Write-Err "mpv plugin directory: $($script:PluginDir)"
    Write-Err 'Remove only paths you recognize; user config/state and downloads must be preserved.'
}

function Invoke-DryRun {
    Write-Check "Platform: Windows $($env:PROCESSOR_ARCHITECTURE)"
    Write-Check "Install directory: $($script:InstallDir)"
    Write-Check "PATH shim: $($script:ShimPath)"
    Write-Check "Start Menu shortcut: $($script:LauncherPath)"
    $manifestPath = Join-Path $script:InstallDir '.tuitube-install.json'
    if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
        $script:OldManifest = Read-Manifest $manifestPath
        $script:OldManifestOk = $null -ne $script:OldManifest
    }
    $bundle = Join-Path $script:PluginSubdir 'main.dll'
    Write-Check "Plugin target: $bundle"
    foreach ($path in @(Get-OwnedPluginPaths)) {
        if (Test-PathEqual (Split-Path -Parent $path) $script:PluginDir) {
            Write-Check "Would migrate managed flat mpv plugin file: $path"
        }
    }
    if ($script:Version) {
        Write-Check "Version: $($script:Version)"
    } else {
        Write-Check 'Version: latest available release (resolved during the real install)'
    }
    if ($script:NoYtdlp) {
        Write-Check "Archive: $($script:SlimArchive) (requires mpv on PATH)"
    } else {
        Write-Check "Archive: $($script:BundledArchive) (includes mpv.exe and yt-dlp.exe)"
    }
    Write-Check "Download tool: PowerShell Invoke-WebRequest"
    Write-Check "Archive extractor: System.IO.Compression.ZipFile"
    Write-Check "Checksum tool: Get-Sha256FileHash SHA256"
    if (Test-CommandAvailable 'mpv') {
        Write-Check "mpv: present at $(Get-CommandPath 'mpv')"
    } elseif ($script:InstallMpv) {
        Write-Check 'mpv: missing; would install with winget/scoop (-InstallMpv -Yes)'
    } elseif ($script:NoYtdlp) {
        Write-Warn 'mpv: missing; the slim archive requires mpv and the real install would fail'
    } else {
        Write-Check 'mpv: missing from PATH; the bundled archive supplies mpv.exe'
    }
    if (Test-CommandAvailable 'ffmpeg') {
        Write-Check "ffmpeg: present at $(Get-CommandPath 'ffmpeg')"
    } elseif ($script:InstallFfmpeg) {
        Write-Check 'ffmpeg: missing; would install with winget/scoop (-InstallFfmpeg -Yes)'
    } else {
        Write-Warn 'ffmpeg: missing; downloads will use the single-file fallback (often 360p)'
    }
    Install-DenoPackage
    Write-Install "Would stage beside $($script:InstallDir), verify checksums, smoke-test, and swap atomically"
    Write-Install 'Would update the user PATH only after the app swap and smoke checks pass'
    Write-Check 'Dry run complete; no files or PATH entries were changed'
}

function Invoke-Install([switch]$SkipPluginUpdate) {
    New-TempDir
    Prepare-ManifestState
    Resolve-Release
    Set-ReleaseUrls
    if (-not $SkipPluginUpdate -and $script:OldManifestOk -and $script:OldManifest.plugin_managed -eq $true) {
        $script:InstallPlugin = $true
    }
    if ($script:Update) {
        $script:InstallFfmpeg = $false
        Update-ManagedYtdlp
        Report-UpdateDependencies
    }
    if ($script:OldManifestOk -and $script:OldManifest.version -eq $script:ResolvedVersion -and -not $script:Force) {
        $script:YtdlpManaged = [bool]($script:OldManifest.ytdlp_managed -eq $true)
        $script:YtdlpPath = [string]$script:OldManifest.ytdlp_path
        if (-not (Test-Path -LiteralPath (Join-Path $script:InstallDir 'tuitube.exe') -PathType Leaf)) {
            Write-Check "Manifest says $($script:ResolvedVersion) is installed, but tuitube.exe is missing; repairing"
        } elseif ((Test-InstalledMatchesRelease) -and (Test-InstalledPluginSources)) {
            Write-Check "TuiTube $($script:ResolvedVersion) is already installed at $($script:InstallDir)"
            $script:AlreadyInstalled = $true
            Test-InstalledSmoke
            $script:PreservedFiles = @(Get-ManifestArray $script:OldManifest 'preserved_files')
            $script:ManagedAppFiles = @(Get-ManifestArray $script:OldManifest 'managed_files')
            if ($script:InstallPlugin) { Build-PluginPlan $script:InstallDir }
            $script:MutationStarted = $true
            Install-YtdlpRefresh
            Complete-InstallIntegration
            return
        } else {
            Write-Check "Installed files could not be verified; reinstalling $($script:ResolvedVersion)"
        }
    }

    Test-MpvInitial
    Download-Required $script:SumsUrl (Join-Path $script:TempDir 'SHA256SUMS.txt') 'TuiTube checksums'
    $zip = Join-Path $script:TempDir $script:ArchiveName
    Download-Required $script:ArchiveUrl $zip 'TuiTube archive'
    Verify-Checksum $zip (Join-Path $script:TempDir 'SHA256SUMS.txt') $script:ArchiveName 'TuiTube archive'
    Prepare-Staging
    Test-Archive $zip
    Expand-ArchiveSafe $zip $script:StagingDir
    Preserve-InstallFiles
    if (-not (Test-Path -LiteralPath (Join-Path $script:StagedApp 'tuitube.ico') -PathType Leaf)) {
        $oldIcon = Join-Path $script:InstallDir 'tuitube.ico'
        if ($script:OldManifestOk -and $null -ne $script:OldManifest -and
            (Get-ManifestArray $script:OldManifest 'managed_files') -contains 'tuitube.ico' -and
            (Test-Path -LiteralPath $oldIcon -PathType Leaf)) {
            Copy-Item -LiteralPath $oldIcon -Destination (Join-Path $script:StagedApp 'tuitube.ico') -Force
        }
    }
    $script:IconAvailable = Test-Path -LiteralPath (Join-Path $script:StagedApp 'tuitube.ico') -PathType Leaf
    Prepare-Ytdlp
    $script:ManagedAppFiles = @(Get-ChildItem -LiteralPath $script:StagedApp -Recurse -File -Force |
        ForEach-Object { $_.FullName.Substring($script:StagedApp.Length).TrimStart([char[]]@('\', '/')) })
    Test-StagedSmoke
    Prepare-Plugin
    Preserve-UnmanagedAppFiles
    if ($script:InstallPlugin) {
        Copy-PluginSourcesForInstall
    }
    if ($script:MpvPending -or ($script:NoYtdlp -and $script:InstallMpv -and -not (Test-CommandAvailable 'mpv'))) {
        $script:MpvPending = $true
        Install-MpvPackage
    }
    if (-not $script:Update) {
        Install-FfmpegPackage
    }
    Install-AppSwap
    Install-PreparedYtdlp
    Install-StagedIcon
    $script:IconAvailable = Test-Path -LiteralPath (Join-Path $script:InstallDir 'tuitube.ico') -PathType Leaf
    Test-InstalledSmoke
    Install-YtdlpRefresh
    Complete-InstallIntegration
}

function Complete-InstallIntegration {
    $script:IconAvailable = Test-Path -LiteralPath (Join-Path $script:InstallDir 'tuitube.ico') -PathType Leaf
    Write-Shim
    $script:PathOldRaw = Get-UserPathRaw
    $oldPathManaged = $false
    if ($script:OldManifestOk -and $null -ne $script:OldManifest) {
        $oldPathManaged = $script:OldManifest.path_entry_added -eq $true
    }
    if (-not (Test-PathEntryPresent $script:PathOldRaw $script:BinDir)) {
        $added = Add-UserPathEntry $script:BinDir
        if ($added) {
            $script:PathChanged = $true
            $script:PathEntryAdded = $true
            Send-EnvironmentChange
        }
    } elseif ($oldPathManaged) {
        $script:PathEntryAdded = $true
    }
    Verify-Shim
    if ($script:LauncherEnabled) {
        Write-LauncherEntry
        Test-LauncherEntry
    } elseif ($script:OldManifestOk -and $null -ne $script:OldManifest -and
        $script:OldManifest.launcher_managed -eq $true -and
        -not [string]::IsNullOrEmpty([string]$script:OldManifest.launcher_path)) {
        Preserve-LauncherOwnership
    }
    if ($script:LauncherWritten -and $script:OldManifestOk -and $null -ne $script:OldManifest -and
        $script:OldManifest.launcher_managed -eq $true -and
        -not [string]::IsNullOrEmpty([string]$script:OldManifest.launcher_path) -and
        -not [StringComparer]::OrdinalIgnoreCase.Equals([string]$script:OldManifest.launcher_path, $script:LauncherPath)) {
        Write-Warn "Previous Start Menu shortcut left in place: $($script:OldManifest.launcher_path)"
    }
    if ($script:InstallPlugin) {
        Install-PluginFiles
        Retire-PluginFiles
        $script:ManagedRuntimeDlls = @($script:PluginPlan | Where-Object {
            $_.Runtime -and $script:PluginPaths -contains $_.Target
        } | ForEach-Object { 'tuitube\' + $_.Name })
    } elseif ($script:OldManifestOk -and $script:OldManifest.plugin_managed -eq $true) {
        $script:PluginManaged = $true
        $script:PluginPaths = @(Get-ManifestArray $script:OldManifest 'plugin_paths')
        $script:ManagedRuntimeDlls = @(Get-ManifestArray $script:OldManifest 'managed_runtime_dlls')
    }
    if ($script:TestRoot -and $env:TUITUBE_TEST_FAIL_BEFORE_MANIFEST -eq '1') {
        Fail 9 'Test failure before manifest commit' 'Re-run without failure injection.'
    }
    Write-Manifest
    Complete-Install
}

function Invoke-Main {
    $script:ExitCode = 0
    try {
        Initialize-Color
        Initialize-Arguments
        Assert-PowerShellVersion
        Assert-WindowsPlatform
        Resolve-InstallerPaths
        if ($script:Uninstall) {
            if ($script:DryRun) {
                $manifestPath = Join-Path $script:InstallDir '.tuitube-install.json'
                if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
                    $m = Read-Manifest $manifestPath
                    if ($null -eq $m) {
                        Fail 9 'Refusing destructive uninstall with a corrupt manifest' 'Remove only paths you recognize; user data must be preserved.'
                    }
                    Apply-ManifestBinDir $m
                    Write-Check "Would uninstall using manifest: $manifestPath"
                    Write-Install "Would remove managed app files and PATH shim: $($script:ShimPath)"
                    Write-Check 'Dry run complete; no files or PATH entries were changed'
                } elseif ((Test-Path -LiteralPath $script:InstallDir) -or (Test-Path -LiteralPath $script:ShimPath)) {
                    Fail 9 "Install manifest is missing: $manifestPath" 'Remove only paths you recognize; user data must be preserved.'
                } else {
                    Write-Check "TuiTube is not installed under $($script:InstallDir)"
                }
                return
            }
            Invoke-Uninstall
            return
        }
        if ($script:DryRun) {
            Invoke-DryRun
            return
        }
        Select-Archive
        Test-DestinationPreflight
        $pluginUpdateChoice = $null
        if (Test-PromptSupported) {
            Show-Welcome
            # Manifest state is needed early: the launcher question is skipped when a
            # managed shortcut already exists, and the yt-dlp question needs ownership info.
            New-TempDir
            Prepare-ManifestState
            if ($script:Update) {
                Probe-YtdlpUpdate
            }

            # Question 1: operation menu — only when no mode flag was passed on the CLI.
            # (install/update/uninstall selection here behaves exactly like the flags.)
            if (-not $script:Update) {
                $opChoice = Show-Menu 'Choose your operation:' @('Install/Reinstall (recommended)', 'Update', 'Uninstall')
                if ($null -eq $opChoice) {
                    Write-Log 'Installation cancelled; nothing was changed.'
                    return
                }
                if ($opChoice -eq 2) {
                    $script:Update = $true
                    Probe-YtdlpUpdate
                } elseif ($opChoice -eq 3) {
                    Invoke-Uninstall
                    return
                }
            }

            # HARD RULE: update mode never suggests installing additional packages.
            # New plugin, ffmpeg and shortcut installation prompts are install-mode only.
            $oldPluginManaged = $script:OldManifestOk -and ($script:OldManifest.plugin_managed -eq $true)
            if (-not $script:Update) {
                # Question 2: mpv plugin — default flipped to Install; skipped when the
                # manifest already records an installer-managed plugin (nothing to decide).
                # The bundled archive supplies mpv, so the question is also reachable
                # when mpv is not yet on PATH but will ship with TuiTube.
                $mpvUsable = (Test-CommandAvailable 'mpv') -or $script:ArchiveIsBundled
                if ($mpvUsable -and -not $script:InstallPlugin -and -not $oldPluginManaged) {
                    $pluginQuestion = 'The selected bundle includes mpv. Install the TuiTube plugin to browse YouTube inside mpv?'
                    if (Test-CommandAvailable 'mpv') {
                        $pluginQuestion = 'mpv was found. Install the TuiTube plugin to browse YouTube inside mpv?'
                    }
                    $pluginChoice = Show-Menu $pluginQuestion @('Install (recommended)', 'Skip for now')
                    if ($null -eq $pluginChoice) {
                        Write-Log 'Installation cancelled; nothing was changed.'
                        return
                    }
                    if ($pluginChoice -eq 1) { $script:InstallPlugin = $true }
                } elseif ($oldPluginManaged -and -not $script:InstallPlugin) {
                    Write-Check 'The TuiTube mpv plugin is already managed; keeping it installed.'
                }
                # Question 3: ffmpeg — install mode only, only when missing and a
                # package manager is available.
                if (-not (Test-CommandAvailable 'ffmpeg') -and -not $script:InstallFfmpeg -and
                    ((Test-CommandAvailable 'winget') -or (Test-CommandAvailable 'scoop'))) {
                    $ffmpegChoice = Show-Menu 'Install ffmpeg to enable higher-quality video downloads?' @('Install (recommended)', 'No')
                    if ($null -eq $ffmpegChoice) {
                        Write-Log 'Installation cancelled; nothing was changed.'
                        return
                    }
                    if ($ffmpegChoice -eq 1) { $script:InstallFfmpeg = $true }
                }
                if (-not $script:NoYtdlp -and -not (Test-DenoOnPath)) {
                    $script:DenoManager = Get-DenoManager
                    if ($script:DenoManager) {
                        $denoManagerName = [IO.Path]::GetFileNameWithoutExtension($script:DenoManager)
                        $denoChoice = Show-Menu "Deno helps yt-dlp solve YouTube challenges. Install it with $denoManagerName?" @('Install (recommended)', 'Skip for now')
                        if ($null -eq $denoChoice) {
                            Write-Log 'Installation cancelled; nothing was changed.'
                            return
                        }
                        if ($denoChoice -eq 1) { $script:InstallDeno = $true }
                    }
                }
                # Start Menu shortcut — skipped when a managed shortcut
                # already exists (reinstall of an existing install keeps it as-is).
                $oldLauncherManaged = $script:OldManifestOk -and $null -ne $script:OldManifest -and
                    ($script:OldManifest.launcher_managed -eq $true)
                if (-not $oldLauncherManaged) {
                    $launcherChoice = Show-Menu 'Create a Start Menu shortcut for TuiTube?' @('Yes  (recommended)', 'No')
                    if ($null -eq $launcherChoice) {
                        Write-Log 'Installation cancelled; nothing was changed.'
                        return
                    }
                    if ($launcherChoice -eq 2) { $script:LauncherEnabled = $false }
                }
            } else {
                # Question 5 (update mode only): managed yt-dlp refresh, asked up front.
                if ($script:YtdlpUpdateAvailable) {
                    $ytdlpChoice = Show-Menu "Update TuiTube-managed yt-dlp? ($($script:YtdlpUpdateCurrent) -> $($script:YtdlpUpdateLatest))" @('Yes  (recommended)', 'No')
                    if ($null -eq $ytdlpChoice) {
                        Write-Log 'Installation cancelled; nothing was changed.'
                        return
                    }
                    if ($ytdlpChoice -eq 1) { $script:YtdlpUpdateConsent = $true }
                }
                if ($oldPluginManaged -and -not $script:InstallPlugin) {
                    $pluginUpdateChoice = Show-Menu 'Update the TuiTube-managed mpv plugin?' @('Yes (recommended)', 'No')
                    if ($null -eq $pluginUpdateChoice) {
                        Write-Log 'Installation cancelled; nothing was changed.'
                        return
                    }
                    if ($pluginUpdateChoice -eq 1) { $script:InstallPlugin = $true }
                }
            }

            # Question 6: aligned two-column summary + proceed confirmation.
            $proceedChoice = $null
            if ($script:Update) {
                Show-PromptLine ''
                Show-PromptLine 'Update summary:'
                Write-SummaryRow 'Operation' 'Update'
                Write-SummaryRow 'Location' $script:InstallDir
                Write-SummaryRow 'Command' $script:ShimPath
                Show-PromptLine 'User configuration, history and downloads are kept.'
                if ($script:YtdlpUpdateAvailable) {
                    if ($script:YtdlpUpdateConsent) {
                        Write-SummaryRow 'yt-dlp' "Yes ($($script:YtdlpUpdateCurrent) -> $($script:YtdlpUpdateLatest))"
                    } else {
                        Write-SummaryRow 'yt-dlp' 'Skip'
                    }
                }
                if ($script:InstallPlugin) {
                    Write-SummaryRow 'mpv plugin' 'Yes'
                } elseif ($pluginUpdateChoice -eq 2) {
                    Write-SummaryRow 'mpv plugin' 'Skip'
                }
                $proceedChoice = Show-Menu 'Proceed with update?' @('Yes  (recommended)', 'No, cancel')
            } else {
                Show-PromptLine ''
                Show-PromptLine 'Installation summary:'
                Write-SummaryRow 'Operation' 'Install'
                Write-SummaryRow 'Location' $script:InstallDir
                Write-SummaryRow 'Command' $script:ShimPath
                Show-PromptLine 'User configuration, history and downloads are kept.'
                # No plugin row when the manifest already records an installer-managed
                # plugin: there is nothing to decide and 'Skip' would be misleading
                # (the plugin stays installed).
                if ($mpvUsable -and -not $oldPluginManaged) {
                    if ($script:InstallPlugin) {
                        Write-SummaryRow 'mpv plugin' 'Install'
                    } else {
                        Write-SummaryRow 'mpv plugin' 'Skip'
                    }
                }
                if (-not (Test-CommandAvailable 'ffmpeg')) {
                    if ($script:InstallFfmpeg) {
                        Write-SummaryRow 'ffmpeg' 'Install'
                        $ffmpegManager = if (Test-CommandAvailable 'winget') { 'winget' } else { 'scoop' }
                        Show-PromptLine "FFmpeg uses the detected system package manager ($ffmpegManager); it may request elevation."
                        Show-PromptLine 'System package changes are separate from app rollback.'
                    } else {
                        Write-SummaryRow 'ffmpeg' 'Skip'
                    }
                }
                if ($script:DenoManager) {
                    if ($script:InstallDeno) {
                        Write-SummaryRow 'Deno' "Install with $denoManagerName (may request elevation)"
                        Show-PromptLine 'Deno is managed separately and stays installed after TuiTube removal.'
                    } else {
                        Write-SummaryRow 'Deno' 'Skip'
                    }
                }
                if ($script:LauncherEnabled) {
                    Write-SummaryRow 'Start Menu shortcut' 'Yes'
                } else {
                    Write-SummaryRow 'Start Menu shortcut' 'No'
                }
                $proceedChoice = Show-Menu 'Proceed with installation?' @('Yes  (recommended)', 'No, cancel')
            }
            if ($proceedChoice -ne 1) {
                Write-Log 'Installation cancelled; nothing was changed.'
                return
            }
        } elseif (-not $script:Yes -and $env:TUITUBE_TEST_NONINTERACTIVE -ne '1') {
            Write-Warn 'Non-interactive input; using recommended defaults.'
        }
        if ($script:InstallPlugin) {
            Test-WritableTarget $script:PluginDir 'mpv plugin directory'
        }
        Invoke-Install -SkipPluginUpdate:($pluginUpdateChoice -eq 2)
    } catch {
        $ex = $_.Exception
        $code = 1
        if ($null -ne $ex.Data -and $ex.Data.Contains('ExitCode')) {
            $code = [int]$ex.Data['ExitCode']
        }
        $reported = $false
        $skip = $false
        if ($null -ne $ex.Data -and $ex.Data.Contains('Reported')) {
            $reported = [bool]$ex.Data['Reported']
        }
        if ($null -ne $ex.Data -and $ex.Data.Contains('Skip')) {
            $skip = [bool]$ex.Data['Skip']
        }
        if (-not $reported -and -not $skip) {
            Write-Err "Unexpected installer error: $($ex.Message)"
        }
        $script:ExitCode = $code
    } finally {
        Cleanup
    }
    # When piped via `irm ... | iex` there is no script file ($PSCommandPath is empty)
    # and a bare `exit` would close the user's interactive console window. Only exit
    # the process when running as a file; in the host set LASTEXITCODE instead so
    # scripted callers can still inspect the result.
    if ($PSCommandPath) {
        exit $script:ExitCode
    }
    $global:LASTEXITCODE = $script:ExitCode
}

Invoke-Main
