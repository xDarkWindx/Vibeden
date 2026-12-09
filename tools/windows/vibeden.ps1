# SPDX-FileCopyrightText: Copyright 2026 Vibeden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

<#
.SYNOPSIS
    Configure, build, deploy and run Vibeden on Windows, and collect the logs of each run.

.DESCRIPTION
    One entry point for the local workflow. Paths and CMake options live in a local config file
    (vibeden.local.psd1, next to this script, not committed), created from vibeden.local.example.psd1
    on the first use. The environment profiles of the runs are tracked: vibeden.profiles.psd1, read
    from the main tree on every use, so a pull brings the new ones; the local file may add its own
    under LocalProfiles.

    Actions:
      menu       (default) an interactive menu
      status     the commits of each tree, the deployed executables and the profiles
      update     git fetch + fast-forward the main tree to origin/<Branch>
      configure  load MSVC, run CMake (every time: it also refreshes the version in the log)
      build      configure, then build vibeden and vibeden-cli
      deploy     copy the build into the install folder, renamed, with BUILD-INFO
      all        update, build and deploy
      pai        fetch, check out a chosen commit in the Pai tree (-Commit, or asked), build and deploy it
      run        start the deployed executable with a profile; save the log of the run when it closes. -Profile
                 takes a name, several composed ('medio combo'), NAME=value pairs, or a mix (README, "Profiles");
                 without it, the profile 'play' (no variables)
      logs       list the saved logs, pack them into a zip to send (-Pack), or push them to the logs branch of
                 origin for the planner to fetch (-Push). Both then prune logs\archived, and -Push the branch too
                 (tools\logs-prune: 8 working runs per game plus the performance history; LogsKeepPerGame). The
                 logs not yet pushed or packed are never touched, nor the last LogsKeepDays days of logs\archived
      tests      configure and build the Catch2 'tests' target in its own build folder (TestBuildDir), run it
                 with a filter (-Filter, else TestFilter of the config, else every test) and save its output
                 as a log; -Scenarios also runs the L4 isolated-process scenarios (needs Python)

    -Tree Main is the source tree (Source); -Tree Pai is the second tree (ParentSource), built into the same
    install folder as <ExeBase>-pai.exe, for A/B runs against an older commit.

.EXAMPLE
    .\vibeden.ps1 all
    .\vibeden.ps1 build -Tree Pai
    .\vibeden.ps1 pai -Commit 9657d6d
    .\vibeden.ps1 run
    .\vibeden.ps1 run -Profile combo
    .\vibeden.ps1 run -Profile base -Tree Pai
    .\vibeden.ps1 run -Profile 'medio combo'
    .\vibeden.ps1 run -Profile 'base EDEN_POLICY=contained_images=keep,native_table_pointers=off'
    .\vibeden.ps1 logs -Pack
    .\vibeden.ps1 logs -Push
    .\vibeden.ps1 tests
    .\vibeden.ps1 tests -Filter '[upload-reorder]'
    .\vibeden.ps1 tests -Scenarios
    .\vibeden.ps1 build -Pgo Generate; .\vibeden.ps1 deploy -Pgo Generate
    .\vibeden.ps1 run -Pgo Generate -Profile base
    .\vibeden.ps1 build -Pgo Use; .\vibeden.ps1 deploy -Pgo Use

    -Game <path>: run opens that game at once (the emulator's -g), for a run an agent drives through the debug server
    (docs/debug-server.md); without it the game list opens, as before.
    -DebugServer: run also sets EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545, so the log keeps the profile's name (as a variable
    typed into the profile it would be 'custom').
    -Clang: the main tree built with clang-cl instead of cl (README, "Clang build"); own build folder (<BuildDir>-clang)
    and executable (<ExeBase>-clang.exe).
    -Pgo Generate / Use: MSVC profile-guided optimization of the main tree (README, "PGO build"). Own build folders
    and own executable names (<ExeBase>-pgogen.exe, <ExeBase>-pgo.exe); the normal build and deploy are not touched.
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet('menu', 'status', 'update', 'configure', 'build', 'deploy', 'all', 'pai', 'run', 'logs', 'tests')]
    [string]$Action = 'menu',
    [ValidateSet('Main', 'Pai')]
    [string]$Tree = 'Main',
    [string]$Profile = '',
    [string]$ConfigFile = '',
    [string]$Filter = '',
    [string]$Commit = '',
    [switch]$Fresh,
    [switch]$Pack,
    [switch]$Push,
    [switch]$NoWait,
    [switch]$Scenarios,
    [ValidateSet('Off', 'Generate', 'Use')]
    [string]$Pgo = 'Off',
    [switch]$Clang,
    [switch]$KeepGoing,
    [string]$Game = '',
    [switch]$DebugServer
)

$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------------------------------------- config

function Get-Config {
    $path = $ConfigFile
    if (-not $path) { $path = Join-Path $PSScriptRoot 'vibeden.local.psd1' }
    if (-not (Test-Path $path)) {
        $example = Join-Path $PSScriptRoot 'vibeden.local.example.psd1'
        Copy-Item $example $path
        Write-Host "Created $path from the example. Check the paths in it, then run again." -ForegroundColor Yellow
        exit 0
    }
    $cfg = Import-PowerShellDataFile $path
    foreach ($key in 'Source', 'Install', 'BuildDir', 'BuildType', 'Generator', 'ExeBase', 'Branch') {
        if (-not $cfg.ContainsKey($key)) { throw "Config $path has no '$key'." }
    }
    # The profiles: the local ones (LocalProfiles; optional), then the ones the repository tracks, read from the main
    # tree (so a pull brings them), else from next to this script. A local profile with a tracked name is replaced. A
    # "Profiles" block left in the local config by an older version of this script is not read (it held a copy of the
    # example's profiles, removed ones included); a name that is not found says so (Get-UnknownProfileHint).
    $cfg['IgnoredLocalProfiles'] = 0
    if ($cfg.ContainsKey('Profiles') -and $null -ne $cfg['Profiles']) { $cfg['IgnoredLocalProfiles'] = @($cfg['Profiles'].Keys).Count }
    $cfg['Profiles'] = @{ }
    if ($cfg.ContainsKey('LocalProfiles') -and $null -ne $cfg['LocalProfiles']) {
        foreach ($name in @($cfg['LocalProfiles'].Keys)) { $cfg['Profiles'][$name] = $cfg['LocalProfiles'][$name] }
    }
    $tracked = Join-Path $cfg['Source'] 'tools\windows\vibeden.profiles.psd1'
    if (-not (Test-Path $tracked)) { $tracked = Join-Path $PSScriptRoot 'vibeden.profiles.psd1' }
    $cfg['TrackedProfilesPath'] = '(none)'
    if (Test-Path $tracked) {
        # A tracked file that does not parse must not lock every action (update is what brings the fixed one).
        try {
            $trackedProfiles = (Import-PowerShellDataFile $tracked)['Profiles']
            foreach ($name in @($trackedProfiles.Keys)) { $cfg['Profiles'][$name] = $trackedProfiles[$name] }
            $cfg['TrackedProfilesPath'] = $tracked
        } catch {
            Write-Host "WARNING: cannot read $tracked ($($_.Exception.Message)): only the local profiles." -ForegroundColor Red
        }
    } else {
        Write-Host "NOTE: no vibeden.profiles.psd1 in $($cfg['Source'])\tools\windows nor next to this script: only the local profiles." -ForegroundColor Yellow
    }
    $cfg['Path'] = $path
    return $cfg
}

function Get-TreeDir($cfg, $tree) {
    if ($tree -eq 'Pai') {
        if (-not $cfg.ParentSource) { throw "Config has no ParentSource for -Tree Pai." }
        return $cfg.ParentSource
    }
    return $cfg.Source
}

# What the build really used, read from its CMake cache (the config file may have changed since).
function Get-CacheValue($build, $name) {
    $cache = Join-Path $build 'CMakeCache.txt'
    if (-not (Test-Path $cache)) { return '(no CMakeCache.txt)' }
    $line = Select-String -Path $cache -Pattern "^$name(:[A-Z]+)?=" | Select-Object -First 1
    if (-not $line) { return '(not set)' }
    return ($line.Line -split '=', 2)[1]
}

function Get-DeployedName($cfg, $tree) {
    if ($tree -eq 'Pai') { return "$($cfg.ExeBase)-pai" }
    return "$($cfg.ExeBase)$(Get-PgoSuffix)"
}

# PGO modes (-Pgo) keep their own build folder and executable names, so the normal build tree is never invalidated.
# Generate and Use share ONE folder: the /GL objects are the same in both, so Use only links again.
function Get-PgoSuffix {
    # -Clang (clang-cl instead of cl, the compiler the reference forks ship with): its own folder and executable too.
    if ($Clang) { return '-clang' }
    switch ($Pgo) { 'Generate' { return '-pgogen' } 'Use' { return '-pgo' } default { return '' } }
}

function Get-BuildDirName($cfg) {
    if ($Clang) { return "$($cfg.BuildDir)-clang" }
    if ($Pgo -ne 'Off') { return "$($cfg.BuildDir)-pgo" }
    return $cfg.BuildDir
}

function Get-PgoDir($cfg) {
    if ($cfg.PgoDir) { return $cfg.PgoDir }
    return (Join-Path $cfg.Install 'pgo')
}

function Get-GitInfo($dir) {
    # Windows PowerShell turns a redirected stderr line of a native command into an error under 'Stop'.
    $ErrorActionPreference = 'Continue'
    $info = [ordered]@{}
    $info.Commit = (& git -C $dir rev-parse HEAD 2>$null)
    $info.Short = (& git -C $dir rev-parse --short=10 HEAD 2>$null)
    $info.Branch = (& git -C $dir rev-parse --abbrev-ref HEAD 2>$null)
    $info.Subject = (& git -C $dir log -1 --format=%s 2>$null)
    $dirty = (& git -C $dir status --porcelain --untracked-files=no 2>$null)
    $info.Dirty = [bool]$dirty
    return $info
}

# What to add to "not a profile" when the local config still has the block this script no longer reads.
function Get-UnknownProfileHint($cfg) {
    if ($cfg['IgnoredLocalProfiles'] -gt 0) {
        return " (The Profiles block of $($cfg.Path) is no longer read: rename it to LocalProfiles to keep its profiles.)"
    }
    return ''
}

# The profile a run gets when nothing is typed: no variables at all.
$DefaultProfile = 'play'

# The list order (and the numbers of the list): the default profile first, then by name.
function Get-ProfileNames($cfg) {
    $names = @($cfg.Profiles.Keys | Where-Object { $_ -ne $DefaultProfile } | Sort-Object)
    if ($cfg.Profiles.ContainsKey($DefaultProfile)) { $names = @($DefaultProfile) + $names }
    return $names
}

# Variables whose value is a comma list: composing two profiles joins their items instead of conflicting. The parts of
# EDEN_BACK_THREAD_STATS (a level, groups, verify; docs/back-thread-split-plan.md 3.29) are such a list: "base medio"
# runs with "1,2", and the emulator takes the highest level.
$ListVariables = @('EDEN_POLICY', 'EDEN_LIST_DIAG', 'EDEN_BACK_THREAD_STATS')

# Adds $vars to $into. A variable set twice to different values is an error, except the list variables, whose items
# are joined; two EDEN_POLICY items with the same key and different values are an error too (the emulator would take
# one of them, and the run would not be the one asked for).
function Merge-ProfileVars($into, $vars, $origin) {
    foreach ($k in @($vars.Keys)) {
        $v = [string]$vars[$k]
        if (-not $into.ContainsKey($k) -or $into[$k] -eq $v) { $into[$k] = $v; continue }
        if ($ListVariables -notcontains $k) {
            throw "$k gets '$($into[$k])' and '$v' (from $origin): one variable, two values. Keep one."
        }
        $items = [System.Collections.Generic.List[string]]::new()
        foreach ($item in (("$($into[$k]),$v") -split ',')) {
            $item = $item.Trim()
            if (-not $item -or $items.Contains($item)) { continue }
            $key = ($item -split '=', 2)[0]
            $clash = @($items | Where-Object { ($_ -split '=', 2)[0] -eq $key -and $_ -ne $item })
            if ($key -ne $item -and $clash.Count -gt 0) {
                throw "$k sets '$($clash[0])' and '$item' (from $origin): one key, two values. Keep one."
            }
            $items.Add($item)
        }
        $into[$k] = $items -join ','
    }
}

# Splits a typed spec into tokens. Outside quotes: whitespace, ';' and '+' separate tokens, any number of them in a row;
# whitespace next to '=' or ',' is dropped, so "EDEN_POLICY = a=b, c=d" is one token. Inside "..." or '...' every
# character is kept (a value with a space needs them) and the quotes themselves are removed. An unclosed quote is an
# error, not a guess.
function Split-ProfileSpec($spec) {
    $tokens = [System.Collections.Generic.List[string]]::new()
    $current = [System.Text.StringBuilder]::new()
    $open = $false
    $quote = [char]0
    $quoted = $false
    $afterQuote = $false   # the last character of the token came from inside quotes: a '=' there joins nothing
    for ($i = 0; $i -lt $spec.Length; $i++) {
        $c = $spec[$i]
        if ($open) {
            if ($c -eq $quote) { $open = $false; $afterQuote = $true } else { [void]$current.Append($c) }
            continue
        }
        if ($c -eq [char]'"' -or $c -eq [char]"'") { $open = $true; $quote = $c; $quoted = $true; continue }
        if ([char]::IsWhiteSpace($c)) {
            $last = if ($current.Length -gt 0 -and -not $afterQuote) { $current.ToString()[-1] } else { [char]0 }
            $j = $i
            while ($j -lt $spec.Length -and [char]::IsWhiteSpace($spec[$j])) { $j++ }
            $next = if ($j -lt $spec.Length) { $spec[$j] } else { [char]0 }
            if ($last -eq [char]'=' -or $last -eq [char]',' -or $next -eq [char]'=' -or $next -eq [char]',') { continue }
        }
        if ([char]::IsWhiteSpace($c) -or $c -eq [char]';' -or $c -eq [char]'+') {
            if ($current.Length -gt 0 -or $quoted) { $tokens.Add($current.ToString()) }
            [void]$current.Clear()
            $quoted = $false
            $afterQuote = $false
            continue
        }
        [void]$current.Append($c)
        $afterQuote = $false
    }
    if ($open) { throw "Unclosed $quote in '$spec'." }
    if ($current.Length -gt 0 -or $quoted) { $tokens.Add($current.ToString()) }
    return , $tokens.ToArray()
}

# The value a typed variable gets: no space at the ends; for a comma list ($ListVariables) no space around
# the items or their '=', and no empty item. Spaces inside a value of any other variable are kept.
function Normalize-ProfileValue($name, $value) {
    $value = "$value".Trim()
    if ($ListVariables -notcontains $name) { return $value }
    $items = @($value -split ',' | ForEach-Object { ($_.Trim() -replace '\s*=\s*', '=') } | Where-Object { $_ })
    return $items -join ','
}

# What to run, from a profile spec: a profile name or its number in the list, several of them composed ("base keep",
# "base+keep"), NAME=value pairs typed on the spot, or a mix ("base; EDEN_POLICY=contained_images=keep"). Token rules:
# Split-ProfileSpec. Variable names are upper case, so a lower-case "key=value" left outside the value by a stray
# space or comma is refused instead of becoming a variable. Returns @{ Label; Vars; Spec; Typed; Custom }: Label names
# the log file, Spec is the spec as read (one canonical line, also what the recent list keeps), Typed as typed.
function Resolve-ProfileSpec($cfg, $spec) {
    $typedSpec = "$spec"
    $spec = $typedSpec.Trim()
    $names = @(Get-ProfileNames $cfg)
    if (-not $spec) { throw "No profile given. Profiles: $($names -join ', ')" }
    if ($cfg.Profiles.ContainsKey($spec)) {
        return @{ Label = $spec; Vars = $cfg.Profiles[$spec]; Spec = $spec; Typed = $typedSpec; Custom = $false }
    }
    $vars = @{}
    $labels = @()
    $read = @()
    $typed = $false
    $tokens = Split-ProfileSpec $spec
    if ($tokens.Count -eq 0) { throw "Nothing to run in '$spec'." }
    foreach ($token in $tokens) {
        if ($token -match '^([A-Za-z_][A-Za-z0-9_]*)=(.*)$') {
            # Both groups now: any later -match (the case test below included) replaces $Matches.
            $name = $Matches[1]
            $rawValue = $Matches[2]
            if ($name -cnotmatch '^[A-Z_][A-Z0-9_]*$') {
                throw "'$token': variable names are upper case. If it belongs to the value before it, quote that value or drop the space."
            }
            $value = Normalize-ProfileValue $name $rawValue
            if (-not $value) { throw "$name has no value in '$token' (an empty value would unset it; leave it out instead)." }
            Merge-ProfileVars $vars @{ $name = $value } "'$token'"
            $read += $(if ($value -match '[\s;+]') { "$name=""$value""" } else { "$name=$value" })
            $typed = $true
            continue
        }
        $profileName = $null
        if ($cfg.Profiles.ContainsKey($token)) { $profileName = $token }
        elseif ($token -match '^\d{1,4}$') {
            $n = [int]$token
            if ($n -lt 1 -or $n -gt $names.Count) { throw "No profile number $token (1 to $($names.Count))." }
            $profileName = $names[$n - 1]
        }
        if (-not $profileName) {
            throw "'$token' is neither a profile nor NAME=value. Profiles: $($names -join ', ')$(Get-UnknownProfileHint $cfg)"
        }
        Merge-ProfileVars $vars $cfg.Profiles[$profileName] "profile '$profileName'"
        $labels += $profileName
        $read += $profileName
    }
    # One profile alone (by its number, say) is that profile, not a custom run: no spec lines, no recent entry.
    if (-not $typed -and $labels.Count -eq 1) {
        return @{ Label = $labels[0]; Vars = $cfg.Profiles[$labels[0]]; Spec = $labels[0]; Typed = $typedSpec; Custom = $false }
    }
    # A composition of named profiles keeps their names in the log file; anything typed is 'custom' (the .info lists
    # every variable either way).
    $label = if ($typed) { 'custom' } else { $labels -join '+' }
    return @{ Label = $label; Vars = $vars; Spec = ($read -join '; '); Typed = $typedSpec; Custom = $true }
}

# The custom specs run lately, newest first, next to the local config so they survive checkouts and deploys.
function Get-RecentSpecsPath($cfg) {
    return Join-Path ([System.IO.Path]::GetDirectoryName((Resolve-Path $cfg.Path).Path)) 'vibeden.recent.txt'
}

function Get-RecentSpecs($cfg) {
    $path = Get-RecentSpecsPath $cfg
    if (-not (Test-Path $path)) { return @() }
    return @(Get-Content $path | Where-Object { "$_".Trim() })
}

function Add-RecentSpec($cfg, $spec) {
    $recent = @($spec) + @(Get-RecentSpecs $cfg | Where-Object { $_ -ne $spec }) | Select-Object -First 8
    try { Set-Content (Get-RecentSpecsPath $cfg) $recent -Encoding UTF8 }
    catch { Write-Host "NOTE: could not save the recent specs ($($_.Exception.Message))." -ForegroundColor Yellow }
}

# The EDEN_* names the emulator's source reads in a tree (the tests' own variables are left out), to catch a
# mistyped or removed variable in a profile: the emulator would ignore it in silence. $null when it cannot tell.
function Get-KnownVariables($dir) {
    if (-not $dir -or -not (Test-Path $dir)) { return $null }
    # Windows PowerShell turns a redirected stderr line of a native command into an error under 'Stop'.
    $ErrorActionPreference = 'Continue'
    # The quoted names are picked here, not by git: Windows PowerShell drops a double quote inside a native argument.
    $lines = @(& git -C $dir grep -h -E 'EDEN_[A-Z0-9_]+' -- src ':(exclude)src/tests' 2>$null)
    if ($LASTEXITCODE -ne 0) { return $null }
    $names = @($lines | ForEach-Object { [regex]::Matches("$_", '"(EDEN_[A-Z0-9_]+)"') } |
        ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
    if ($names.Count -eq 0) { return $null }
    return $names
}

# The 'Commit:' value of a deployed executable's BUILD-INFO, or $null.
function Get-DeployedCommit($cfg, $tree) {
    $infoFile = Join-Path $cfg.Install "BUILD-INFO-$(Get-DeployedName $cfg $tree).txt"
    if (-not (Test-Path $infoFile)) { return $null }
    $line = Get-Content $infoFile | Where-Object { $_ -like 'Commit:*' } | Select-Object -First 1
    if (-not $line) { return $null }
    return ($line -replace '^Commit:\s*', '')
}

# A failed build leaves the previous executable deployed, and the menu redraws the status right after the error: say
# plainly when the deployed executable is not the tree's commit, so a run of an old build is not taken for the new one.
# Returns the warning text, or $null when they match (or there is nothing to compare).
function Get-StaleDeployWarning($cfg, $tree) {
    $deployed = Get-DeployedCommit $cfg $tree
    if (-not $deployed) { return $null }
    $deployedHash = ($deployed -split '\s+')[0]
    $dir = Get-TreeDir $cfg $tree
    if (-not (Test-Path $dir)) { return $null }
    $git = Get-GitInfo $dir
    if (-not $git.Commit -or $git.Commit -eq $deployedHash) { return $null }
    $short = $deployedHash.Substring(0, [Math]::Min(10, $deployedHash.Length))
    return "$tree`: the deployed executable is $short, the tree is $($git.Short): the last build did not finish or was not deployed (build + deploy again)"
}

# ---------------------------------------------------------------------------------------------- build

function Enter-Msvc($dir) {
    if ($env:VCToolsInstallDir) { return }
    $loader = Join-Path $dir 'tools\windows\load-msvc-env.ps1'
    if (-not (Test-Path $loader)) { throw "MSVC loader not found: $loader" }
    & $loader
    if (-not $env:VCToolsInstallDir) { throw "MSVC environment did not load." }
}

function Invoke-Configure($cfg, $tree, $buildDir = $null, $extraArgs = @()) {
    $dir = Get-TreeDir $cfg $tree
    if (-not $buildDir) { $buildDir = $cfg.BuildDir }
    $build = Join-Path $dir $buildDir
    Enter-Msvc $dir
    # CPM applies patches with Git's patch.exe; append it so Git's link.exe never shadows MSVC's.
    $gitUsr = 'C:\Program Files\Git\usr\bin'
    if ((Test-Path $gitUsr) -and ($env:PATH -notlike "*$gitUsr*")) { $env:PATH = "$env:PATH;$gitUsr" }
    if ($Fresh -and (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
        Write-Host "Fresh: removing the CMake cache of $build" -ForegroundColor Yellow
        Remove-Item (Join-Path $build 'CMakeCache.txt') -Force
        if (Test-Path (Join-Path $build 'CMakeFiles')) { Remove-Item (Join-Path $build 'CMakeFiles') -Recurse -Force }
    }
    # The project sets its MSVC options only for Release (src/CMakeLists.txt): another type keeps CMake's defaults
    # (RelWithDebInfo: /Ob1, less inlining), so its executable is slower and cannot be compared with a Release arm,
    # even with Release's linker flags copied over. For a profiler, keep Release and add
    # -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded (see vibeden.local.example.psd1).
    if ($cfg.BuildType -ne 'Release') {
        Write-Host "WARNING: BuildType is '$($cfg.BuildType)', not Release: slower code, not comparable with a Release build." -ForegroundColor Yellow
    }
    $cmakeArgs = @('-S', $dir, '-B', $build, '-G', $cfg.Generator, "-DCMAKE_BUILD_TYPE=$($cfg.BuildType)")
    if ($cfg.CMakeArgs) { $cmakeArgs += $cfg.CMakeArgs }
    # Later -D options win in CMake, so the overrides of a special build (tests) go after the config's arguments.
    if ($extraArgs) { $cmakeArgs += $extraArgs }
    Write-Host "cmake $($cmakeArgs -join ' ')" -ForegroundColor Cyan
    & cmake @cmakeArgs
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)." }
}

# The CMake arguments of a PGO build (src/CMakeLists.txt, CMakeModules/VibedenPgo.cmake). Generate: the linker writes the
# .pgd of the instrumented build. Use: the .pgc files the instrumented run left are merged into a copy of that .pgd
# (the original stays, so the merge can be repeated), and the optimized build reads the copy. Stops, never falls back to
# an ordinary build, when there is nothing to use.
function Get-PgoArgs($cfg, $tree) {
    $dir = Get-TreeDir $cfg $tree
    $pgoDir = Get-PgoDir $cfg
    $pgd = Join-Path $pgoDir 'vibeden.pgd'
    Enter-Msvc $dir
    if ($Pgo -eq 'Generate') {
        New-Item -ItemType Directory -Force $pgoDir | Out-Null
        Write-Host "PGO mode: GENERATE (instrumented build; slow, never measure with it). Profile database written to $pgd" -ForegroundColor Yellow
        return @('-DVIBEDEN_PGO=GENERATE', "-DVIBEDEN_PGO_PGD=$pgd")
    }
    if (-not (Test-Path $pgd)) { throw "PGO Use: $pgd not found. Build with -Pgo Generate, deploy, play and exit the emulator first." }
    $genBin = Join-Path (Join-Path $dir (Get-BuildDirName $cfg)) 'bin'
    # The run writes its .pgc next to the .pgd it was linked with or next to the executable, depending on the toolset.
    $found = @(@($pgoDir, $cfg.Install, $genBin, (Join-Path $pgoDir 'runs')) | Where-Object { Test-Path $_ } |
        ForEach-Object { Get-ChildItem $_ -Filter '*.pgc' -File } |
        Where-Object { $_.LastWriteTime -gt (Get-Item $pgd).LastWriteTime })
    if ($found.Count -eq 0) { throw "PGO Use: no .pgc file newer than $pgd in $pgoDir, $($cfg.Install), $genBin or $pgoDir\runs. Run the instrumented executable ($($cfg.ExeBase)-pgogen.exe) and exit it normally." }
    $pgomgr = Get-Command pgomgr.exe -ErrorAction SilentlyContinue
    if (-not $pgomgr) { throw 'PGO Use: pgomgr.exe not found in the MSVC environment.' }
    $runs = Join-Path $pgoDir 'runs'
    New-Item -ItemType Directory -Force $runs | Out-Null
    $copies = @($found | ForEach-Object {
            $to = Join-Path $runs $_.Name
            if ($_.FullName -ne $to) { Copy-Item $_.FullName $to -Force }
            $to } | Select-Object -Unique)
    $merged = Join-Path $pgoDir 'vibeden-merged.pgd'
    Copy-Item $pgd $merged -Force
    & $pgomgr.Source /merge @copies $merged
    if ($LASTEXITCODE -ne 0) { throw "pgomgr /merge failed ($LASTEXITCODE)." }
    Write-Host "PGO mode: USE. Profile data read from $merged (merged from $($copies.Count) .pgc file(s): $(($found | ForEach-Object { '{0} {1:n1} MB' -f $_.Name, ($_.Length / 1MB) }) -join ', '))" -ForegroundColor Yellow
    return @('-DVIBEDEN_PGO=USE', "-DVIBEDEN_PGO_PGD=$merged")
}

function Invoke-Build($cfg, $tree) {
    $buildDirName = Get-BuildDirName $cfg
    $extra = @()
    if ($Pgo -ne 'Off') { $extra = Get-PgoArgs $cfg $tree }
    if ($Clang) {
        # Later -D options win in CMake: these replace the cl of the config. clang-cl comes with Visual Studio's
        # "C++ Clang tools for Windows" component and is on the PATH of the MSVC environment once installed.
        if (-not (Get-Command clang-cl.exe -ErrorAction SilentlyContinue)) {
            throw 'clang-cl.exe not found. Install the "C++ Clang tools for Windows" component in the Visual Studio Installer.'
        }
        Write-Host 'Compiler: clang-cl (-Clang). Own build folder and executable; the normal build is not touched.' -ForegroundColor Yellow
        $extra = @('-DCMAKE_C_COMPILER=clang-cl', '-DCMAKE_CXX_COMPILER=clang-cl')
    }
    Invoke-Configure $cfg $tree $buildDirName $extra
    $dir = Get-TreeDir $cfg $tree
    $build = Join-Path $dir $buildDirName
    $targets = @('yuzu', 'yuzu-cmd')
    if ($cfg.Targets) { $targets = $cfg.Targets }
    # PGO profiles the main executable only (one .pgd, one image); nothing else is built in that folder.
    if ($Pgo -ne 'Off') { $targets = @('yuzu') }
    $start = Get-Date
    # -KeepGoing: Ninja goes on after a failed file (-k 0), so one build lists every error of a first port.
    if ($KeepGoing) { & cmake --build $build --target @targets -- -k 0 }
    else { & cmake --build $build --target @targets }
    if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)." }
    Write-Host ("Build of {0} done in {1:n1} min" -f $tree, ((Get-Date) - $start).TotalMinutes) -ForegroundColor Green
}

# ---------------------------------------------------------------------------------------------- tests

# The Catch2 'tests' target, in its own build folder, so the game's build and its deployed executables never change.
# Same configuration as the game build (compiler, Release, CPM), plus the tests and without the frontends.
function Invoke-Tests($cfg, $tree, $filter) {
    $dir = Get-TreeDir $cfg $tree
    $buildDir = if ($cfg.TestBuildDir) { $cfg.TestBuildDir } else { 'build-tests' }
    $build = Join-Path $dir $buildDir
    $overrides = @('-DYUZU_TESTS=ON', '-DENABLE_QT=OFF', '-DYUZU_CMD=OFF', '-DYUZU_ROOM=OFF')
    Invoke-Configure $cfg $tree $buildDir $overrides
    $start = Get-Date
    & cmake --build $build --target tests
    if ($LASTEXITCODE -ne 0) { throw "Build of the tests failed ($LASTEXITCODE)." }
    Write-Host ("Build of the tests of {0} done in {1:n1} min" -f $tree, ((Get-Date) - $start).TotalMinutes) -ForegroundColor Green

    $exe = Join-Path $build 'bin\tests.exe'
    if (-not (Test-Path $exe)) {
        $found = Get-ChildItem $build -Recurse -Filter 'tests.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $found) { throw "tests.exe not found under $build." }
        $exe = $found.FullName
    }
    if (-not $filter) { $filter = $cfg.TestFilter }
    $python = $null
    if ($Scenarios) {
        $python = Get-Command py, python -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $python) { throw 'No Python (py or python) for -Scenarios.' }
    }

    # The tests read EDEN_* variables (the L4 resolves the process environment): run them with none from this session.
    $saved = @{}
    Get-ChildItem Env: | Where-Object { $_.Name -like 'EDEN_*' } | ForEach-Object { $saved[$_.Name] = $_.Value }
    foreach ($k in $saved.Keys) { Remove-Item "Env:$k" }
    $git = Get-GitInfo $dir
    $short = if ($git.Commit) { $git.Commit.Substring(0, 7) } else { 'unknown' }
    $out = Join-Path $cfg.Install 'logs'
    New-Item -ItemType Directory -Force $out | Out-Null
    $stamp = (Get-Date).ToString('yyyyMMdd-HHmmss')
    $file = Join-Path $out "${stamp}_${tree}_tests_${short}.txt"
    $lines = @()
    $code = 0
    $scenarioCode = $null
    try {
        $testArgs = @()
        if ($filter) { $testArgs += $filter }
        Write-Host "tests.exe $($testArgs -join ' ')" -ForegroundColor Cyan
        # Windows PowerShell turns a native command's stderr line into an error under 'Stop'.
        $ErrorActionPreference = 'Continue'
        $lines += & $exe @testArgs 2>&1 | ForEach-Object { "$_" }
        $code = $LASTEXITCODE
        $lines | ForEach-Object { Write-Host $_ }
        if ($Scenarios) {
            $scenarioScript = Join-Path $dir 'tools\policy-harness\scenarios.py'
            $pyArgs = @()
            if ($python.Name -like 'py*.exe' -and $python.Name -notlike 'python*') { $pyArgs += '-3' }
            $pyArgs += @('-I', $scenarioScript, $exe)
            Write-Host "$($python.Name) $($pyArgs -join ' ')" -ForegroundColor Cyan
            $scenarioLines = @(& $python.Source @pyArgs 2>&1 | ForEach-Object { "$_" })
            $scenarioCode = $LASTEXITCODE
            $scenarioLines | ForEach-Object { Write-Host $_ }
            $lines += '# ---- scenarios.py ----'
            $lines += $scenarioLines
        }
    } finally {
        $ErrorActionPreference = 'Stop'
        foreach ($k in $saved.Keys) { Set-Item "Env:$k" $saved[$k] }
    }
    $header = @(
        "# Vibeden tests: tree=$tree build=$build"
        "# Commit:    $($git.Commit)$(if ($git.Dirty) { ' (with local changes)' })"
        "# Branch:    $($git.Branch)"
        "# Subject:   $($git.Subject)"
        "# BuildType: $(Get-CacheValue $build 'CMAKE_BUILD_TYPE')"
        "# Filter:    $(if ($filter) { $filter } else { '(none: every test)' })"
        "# tests.exe exit code: $code (0 = all passed; Catch2 3 returns 42 when an assertion fails)"
    )
    if ($null -ne $scenarioCode) { $header += "# scenarios.py exit code: $scenarioCode" }
    Set-Content $file (($header + '#' + $lines) -join "`r`n") -Encoding UTF8
    Write-Host "Test output saved: $file" -ForegroundColor Green
    if ($code -ne 0 -or ($null -ne $scenarioCode -and $scenarioCode -ne 0)) {
        # A failure must fail the action, not only print: thrown after the log is saved and the environment restored.
        # The menu catches it and stays open; the tests action turns it into exit code 1 (see the main switch).
        throw "Tests FAILED (tests.exe $code$(if ($null -ne $scenarioCode) { ", scenarios $scenarioCode" }))."
    }
    Write-Host 'Tests passed.' -ForegroundColor Green
}

# ---------------------------------------------------------------------------------------------- deploy

function Find-BuiltExe($bin, $names) {
    foreach ($n in $names) {
        $p = Join-Path $bin $n
        if (Test-Path $p) { return $p }
    }
    return $null
}

function Invoke-Deploy($cfg, $tree) {
    $dir = Get-TreeDir $cfg $tree
    $buildDirName = Get-BuildDirName $cfg
    $bin = Join-Path (Join-Path $dir $buildDirName) 'bin'
    if (-not (Test-Path $bin)) { throw "No build output at $bin; run build first." }
    $install = $cfg.Install
    New-Item -ItemType Directory -Force $install | Out-Null
    $name = Get-DeployedName $cfg $tree

    # A running executable cannot be overwritten, and the copy would stop halfway with an unclear error. Main also
    # replaces the shared runtime files, so any process started from the install folder blocks it; Pai only its own.
    $prefix = $install.TrimEnd('\') + '\'
    $running = @(Get-Process -ErrorAction SilentlyContinue | Where-Object {
            $_.Path -and $_.Path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase) -and
            ($tree -eq 'Main' -or $_.ProcessName -in @($name, "$name-cli"))
        })
    if ($running.Count -gt 0) {
        $list = ($running | ForEach-Object { "$($_.ProcessName) (PID $($_.Id))" }) -join ', '
        throw "Close the emulator before deploy: $list is running from $install."
    }

    # The GUI and the CLI, whatever the build names them (eden.exe today, vibeden.exe once renamed).
    $gui = Find-BuiltExe $bin @('vibeden.exe', 'eden.exe')
    $cli = Find-BuiltExe $bin @('vibeden-cli.exe', 'eden-cli.exe')
    if (-not $gui) { throw "No eden.exe or vibeden.exe in $bin." }

    if ($tree -eq 'Main') {
        # Runtime files (Qt DLLs and plugins, MSVC runtime) from the build, so they always match the executable.
        # The portable user folder, symbols and link leftovers are never touched.
        $exclude = @('*.pdb', '*.ilk', '*.lib', '*.exp', 'eden.exe', 'eden-cli.exe', 'vibeden.exe', 'vibeden-cli.exe')
        & robocopy $bin $install /E /NFL /NDL /NJH /NJS /NP /XD (Join-Path $bin 'user') /XF @exclude | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)." }
    }

    # Ship official theme packages and authoring docs directly from the deployed tree (Main or Pai), so
    # incremental builds or Pai deploys always have dist/themes/* next to the executable.
    $themesSrc = Join-Path $dir 'dist\themes'
    if (Test-Path $themesSrc) {
        $themesDst = Join-Path $install 'themes'
        New-Item -ItemType Directory -Force $themesDst | Out-Null
        Get-ChildItem $themesSrc -Directory | ForEach-Object {
            $pkgDst = Join-Path $themesDst $_.Name
            & robocopy $_.FullName $pkgDst /E /NFL /NDL /NJH /NJS /NP | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "robocopy theme '$($_.Name)' failed ($LASTEXITCODE)." }
        }
        $guide = Join-Path $themesSrc 'THEMES.md'
        if (Test-Path $guide) { Copy-Item $guide $install -Force }
    }
    $schema = Join-Path $dir 'docs\config\theme-v1.schema.json'
    if (Test-Path $schema) { Copy-Item $schema $install -Force }

    Copy-Item $gui (Join-Path $install "$name.exe") -Force
    if ($cli) { Copy-Item $cli (Join-Path $install "$name-cli.exe") -Force }

    # Symbols keep their original names (the executable records the PDB name); one folder per tree.
    $sym = Join-Path $install "symbols\$tree$(Get-PgoSuffix)"
    New-Item -ItemType Directory -Force $sym | Out-Null
    $pdbs = @(Get-ChildItem $bin -Filter '*.pdb' | Where-Object { $_.Name -match '^(eden|vibeden)(-cli)?\.pdb$' })
    $pdbs | ForEach-Object { Copy-Item $_.FullName $sym -Force }
    if ($tree -eq 'Main' -and $Pgo -eq 'Off') {
        # Also next to the executable, where a profiler or debugger looks first: a PDB left there by an older deploy
        # is otherwise picked instead of the current one. Only the main tree, since both trees build the same PDB
        # name and the second one would overwrite it.
        $pdbs | ForEach-Object { Copy-Item $_.FullName $install -Force }
    }

    $git = Get-GitInfo $dir
    $infoFile = Join-Path $install "BUILD-INFO-$name.txt"
    @(
        "Tree:      $tree ($dir)"
        "Commit:    $($git.Commit)$(if ($git.Dirty) { ' (with local changes)' })"
        "Branch:    $($git.Branch)"
        "Subject:   $($git.Subject)"
        "Built:     $((Get-Item $gui).LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss'))"
        "Deployed:  $((Get-Date).ToString('yyyy-MM-dd HH:mm:ss')) as $name.exe"
        "BuildType: $(Get-CacheValue (Join-Path $dir $buildDirName) 'CMAKE_BUILD_TYPE')"
        "DebugInfo: $(Get-CacheValue (Join-Path $dir $buildDirName) 'CMAKE_MSVC_DEBUG_INFORMATION_FORMAT')"
        "Pgo:       $(Get-CacheValue (Join-Path $dir $buildDirName) 'VIBEDEN_PGO')"
    ) | Set-Content $infoFile -Encoding UTF8
    if ($Pgo -eq 'Generate') {
        # The instrumented executable loads the PGO runtime; without it next to the executable it does not start.
        $rt = if ($env:VCToolsInstallDir) { Get-ChildItem $env:VCToolsInstallDir -Recurse -Filter 'pgort140.dll' -ErrorAction SilentlyContinue | Where-Object { $_.FullName -match 'x64' } | Select-Object -First 1 }
        if ($rt) { Copy-Item $rt.FullName $install -Force }
        else { Write-Host "WARNING: pgort140.dll not found (load the MSVC environment); copy it next to $name.exe from the MSVC bin\Hostx64\x64 folder." -ForegroundColor Red }
        Write-Host "PGO mode: GENERATE. Play, then exit the emulator normally; the .pgc files land next to $name.exe (or beside the .pgd)." -ForegroundColor Yellow
    }
    Write-Host "Deployed $tree ($($git.Short)) as $install\$name.exe" -ForegroundColor Green
}

# ---------------------------------------------------------------------------------------------- run

function Invoke-Run($cfg, $tree, $spec) {
    if (-not "$spec".Trim()) {
        if (-not $cfg.Profiles.ContainsKey($DefaultProfile)) {
            throw "run needs -Profile <name, composition or NAME=value list>. Profiles: $((Get-ProfileNames $cfg) -join ', ')"
        }
        Write-Host "No profile given: running '$DefaultProfile'." -ForegroundColor Yellow
        $spec = $DefaultProfile
    }
    # A measured round once mixed a Release control with RelWithDebInfo arms: say it at every run, not only at configure.
    if ($cfg.BuildType -ne 'Release') {
        Write-Host "WARNING: BuildType in $($cfg.Path) is '$($cfg.BuildType)', not Release: slower code, do not compare this run with a Release one." -ForegroundColor Red
    }
    $resolved = Resolve-ProfileSpec $cfg $spec
    $profileName = $resolved.Label
    $vars = $resolved.Vars
    # -DebugServer adds the variable to a copy of the profile's variables, not to the profile, and keeps its label.
    if ($DebugServer) {
        $vars = $vars.Clone()
        if ($vars.ContainsKey('EDEN_NX2_DEBUG_SERVER')) {
            Write-Host "-DebugServer: the profile already sets EDEN_NX2_DEBUG_SERVER=$($vars['EDEN_NX2_DEBUG_SERVER']); kept." -ForegroundColor Yellow
        } else {
            $vars['EDEN_NX2_DEBUG_SERVER'] = '127.0.0.1:6545'
        }
    }
    $install = $cfg.Install
    $name = Get-DeployedName $cfg $tree
    $exe = Join-Path $install "$name.exe"
    if (-not (Test-Path $exe)) { throw "$exe not found; deploy first." }
    $stale = Get-StaleDeployWarning $cfg $tree
    if ($stale) { Write-Host "WARNING: $stale. This run is of the OLD executable." -ForegroundColor Red }

    $logDir = Join-Path $install 'user\log'
    $log = Join-Path $logDir 'eden_log.txt'

    # The run gets exactly the profile: every EDEN_* variable of this session is cleared first and put back after.
    # A non-EDEN variable the profile sets (a typed DXVK_HUD, say) is saved too, so the session gets its value back.
    $saved = @{}
    Get-ChildItem Env: | Where-Object { $_.Name -like 'EDEN_*' } | ForEach-Object { $saved[$_.Name] = $_.Value }
    foreach ($k in $vars.Keys) {
        if (-not $saved.ContainsKey($k) -and (Test-Path "Env:$k")) { $saved[$k] = (Get-Item "Env:$k").Value }
    }
    foreach ($k in @($saved.Keys)) { Remove-Item "Env:$k" }
    foreach ($k in $vars.Keys) { Set-Item "Env:$k" ([string]$vars[$k]) }

    $start = Get-Date
    Write-Host "Running $name.exe with profile '$profileName':" -ForegroundColor Cyan
    if ($resolved.Custom) {
        Write-Host "  typed:   $($resolved.Typed)"
        Write-Host "  read as: $($resolved.Spec)"
    }
    $deployedCommit = Get-DeployedCommit $cfg $tree
    if ($deployedCommit) { Write-Host "  build: $deployedCommit" }
    else { Write-Host "  build: unknown (no BUILD-INFO-$name.txt; deploy with this script to record it)" -ForegroundColor Yellow }
    if ($vars.Count -eq 0) { Write-Host '  (no variables)' }
    foreach ($k in ($vars.Keys | Sort-Object)) { Write-Host "  $k=$($vars[$k])" }

    # A variable the source does not read has no effect, and nothing in the emulator says so: warn here and in the
    # .info. Only a warning: the tree may be on another commit than the deployed executable.
    $notes = @()
    $srcDir = if ($tree -eq 'Pai') { $cfg.ParentSource } else { $cfg.Source }
    $edenVars = @($vars.Keys | Where-Object { $_ -like 'EDEN_*' } | Sort-Object)
    if ($edenVars.Count -gt 0) {
        $known = Get-KnownVariables $srcDir
        if ($null -eq $known) {
            $notes += "variable names not checked (no source tree or no git at '$srcDir')"
        } else {
            foreach ($k in $edenVars) {
                if ($known -notcontains $k) {
                    $notes += "$k is not read by the source of the $tree tree (mistyped, removed, or not in that commit yet): no effect"
                }
            }
        }
    }
    foreach ($n in $notes) { Write-Host "  WARNING: $n" -ForegroundColor Yellow }
    # -Game boots that game directly (the emulator's -g); quoted, since game paths have spaces.
    $launch = @{ FilePath = $exe; WorkingDirectory = $install }
    if ($Game) {
        if (-not (Test-Path -LiteralPath $Game)) { throw "-Game: $Game not found." }
        $launch.ArgumentList = @('-g', "`"$Game`"")
    }
    try {
        if ($NoWait) {
            Start-Process @launch | Out-Null
        } else {
            Start-Process @launch -Wait | Out-Null
        }
    } finally {
        foreach ($k in $vars.Keys) { Remove-Item "Env:$k" -ErrorAction SilentlyContinue }
        foreach ($k in $saved.Keys) { Set-Item "Env:$k" $saved[$k] }
    }
    if ($NoWait) {
        Write-Host "Started without waiting: this run's log is NOT saved to logs\. After closing, copy $log by hand." -ForegroundColor Yellow
        return
    }

    if ((Test-Path $log) -and ((Get-Item $log).LastWriteTime -ge $start)) {
        $savedLog = Save-RunLog $cfg $tree $profileName $vars $log $start $notes $(if ($resolved.Custom) { $resolved })
        Show-RunReport $cfg $savedLog
    } else {
        Write-Host "No new log at $log." -ForegroundColor Yellow
    }
    if ($resolved.Custom) { Add-RecentSpec $cfg $resolved.Spec }
}

function Save-RunLog($cfg, $tree, $profileName, $vars, $log, $start, $notes = @(), $custom = $null) {
    # The deployed build, from its BUILD-INFO: the tree may be on another commit by now.
    $name = Get-DeployedName $cfg $tree
    $infoFile = Join-Path $cfg.Install "BUILD-INFO-$name.txt"
    $info = @()
    $short = 'unknown'
    if (Test-Path $infoFile) {
        $info = @(Get-Content $infoFile)
        $commitLine = $info | Where-Object { $_ -like 'Commit:*' } | Select-Object -First 1
        if ($commitLine) {
            $sha = (($commitLine -replace '^Commit:\s*', '') -split '\s')[0]
            if ($sha.Length -ge 7) { $short = $sha.Substring(0, 7) }
        }
    }
    $out = Join-Path $cfg.Install 'logs'
    New-Item -ItemType Directory -Force $out | Out-Null
    $stamp = (Get-Date).ToString('yyyyMMdd-HHmmss')
    $file = Join-Path $out "${stamp}_${tree}_${profileName}_${short}.txt"
    Copy-Item $log $file
    # A header the planner reads first: which build and which variables this log really is.
    $header = @("# Vibeden run: tree=$tree exe=$name.exe profile=$profileName")
    # A custom run says what was typed and how it was read; the variables below are what the emulator got.
    if ($custom) {
        $header += "# profile typed: $($custom.Typed)"
        $header += "# profile read as: $($custom.Spec)"
    }
    if ($info.Count -gt 0) { foreach ($l in $info) { $header += "# $l" } }
    else { $header += "# WARNING: $infoFile not found; the build of this run is unknown" }
    foreach ($k in ($vars.Keys | Sort-Object)) { $header += "# $k=$($vars[$k])" }
    foreach ($n in $notes) { $header += "# WARNING: $n" }
    # Read the copied log, not the profile: preserve every game, error and timestamp in order.
    # SimpleMatch is literal; bare [Policy] as a regex would match a character class.
    $policyLines = @(Select-String -Path $file -Pattern '[Policy]' -SimpleMatch |
        ForEach-Object { $_.Line })
    if ($policyLines.Count -gt 0) {
        foreach ($line in $policyLines) { $header += "# $line" }
    } else {
        $header += '# WARNING: no [Policy] line in this log'
    }
    # The frame-pacing CSVs this run wrote (EDEN_BACK_THREAD_STATS; one per game session), moved next to the saved log.
    $csvs = @()
    if ($start) {
        $csvs = @(Get-ChildItem (Split-Path $log) -Filter 'frametimes_*.csv' -ErrorAction SilentlyContinue |
            Where-Object { $_.LastWriteTime -ge $start } | Sort-Object LastWriteTime)
    }
    $i = 0
    foreach ($c in $csvs) {
        $i++
        $dest = "$file.frametimes$i.csv"
        # Moved, not copied: the emulator's log folder would otherwise keep every CSV forever (the saved run has it).
        Move-Item $c.FullName $dest -Force
        $header += "# frametimes CSV: $($c.Name) -> $(Split-Path $dest -Leaf)"
    }
    if ($vars.ContainsKey('EDEN_BACK_THREAD_STATS') -and $csvs.Count -eq 0) {
        $header += '# WARNING: no frametimes CSV from this run (the build predates the frame statistics, the process was killed, or no game session ended)'
    }
    $header += '#'
    Set-Content "$file.info" ($header -join "`r`n") -Encoding UTF8
    Write-Host "Log saved: $file" -ForegroundColor Green
    return $file
}

# What the run was, on the screen as soon as the emulator closes and at the end of the .info: the options, the signs of
# trouble and the frame rate over time (tools\perf-report, --summary). The user sees whether the run is worth sending
# before sending it. Never fails the run: without Python or the script it says so and goes on.
function Show-RunReport($cfg, $file) {
    if (-not $file -or -not (Test-Path $file)) { return }
    $script = Join-Path $cfg.Source 'tools\perf-report\perf_report.py'
    if (-not (Test-Path $script)) { Write-Host "Run report skipped: $script not found." -ForegroundColor Yellow; return }
    $py = Get-Command python -ErrorAction SilentlyContinue
    if (-not $py) { $py = Get-Command py -ErrorAction SilentlyContinue }
    if (-not $py) { Write-Host 'Run report skipped: no python in PATH.' -ForegroundColor Yellow; return }
    # Windows PowerShell turns a redirected stderr line of a native command into an error under 'Stop'.
    $ErrorActionPreference = 'Continue'
    $text = @(& $py.Source -I $script --summary $file 2>&1 | ForEach-Object { "$_" })
    if ($text.Count -eq 0) { Write-Host 'Run report: the tool printed nothing.' -ForegroundColor Yellow; return }
    Write-Host ''
    foreach ($line in $text) { Write-Host $line }
    $lines = @('# run report (tools/perf-report --summary):') + @($text | ForEach-Object { "# $_" }) + @('#')
    Add-Content "$file.info" ($lines -join "`r`n") -Encoding UTF8
}

# The files of the saved runs that are sent: logs, their .info and frame CSVs, and a CPU profile converted by
# tools\diagsession-json when the user dropped its .json in the folder.
function Get-LogItems($out) {
    return @(Get-ChildItem $out -File | Where-Object {
        $_.Name -like '*.txt' -or $_.Name -like '*.txt.info' -or $_.Name -like '*.txt.frametimes*.csv' -or $_.Name -like '*.json' })
}

# Keeps the saved logs that still serve and removes the rest: tools\logs-prune (the user's rule of 2026-12-09: the
# recent runs whole, then per game 8 working runs without repeats of a build and arm, and the performance history
# outside that count). $toolArgs is 'folder <dir>' or 'branch --repo <dir> --rev <commit>'. Returns the tool's RESULT
# ('unchanged', 'removed=<n>', 'commit=<id>') or $null when it did not run. Never fails a push or a pack: without
# Python or the script, or on an error of the tool, it says so and the logs stay as they are.
# A local debugging session is not disturbed: the logs not yet pushed or packed are not looked at (only logs\archived
# is), and nothing of the LogsKeepDays days (default 3) before the newest run leaves logs\archived, repeats and failed
# starts included. The branch keeps whole only the 24 h before the newest run: it is a mailbox, and it was the 400 MiB.
function Invoke-LogsPrune($cfg, $toolArgs) {
    $keep = 8
    if ($cfg.ContainsKey('LogsKeepPerGame')) { $keep = [int]$cfg.LogsKeepPerGame }
    if ($keep -le 0) { Write-Host 'Logs not pruned: LogsKeepPerGame is 0 in the config.' -ForegroundColor Yellow; return $null }
    $days = 1
    if ($toolArgs[0] -eq 'folder') {
        $days = 3
        if ($cfg.ContainsKey('LogsKeepDays')) { $days = [int]$cfg.LogsKeepDays }
        if ($days -lt 1) { $days = 1 }
    }
    $script = Join-Path $cfg.Source 'tools\logs-prune\logs_prune.py'
    if (-not (Test-Path $script)) { Write-Host "Logs not pruned: $script not found." -ForegroundColor Yellow; return $null }
    $py = Get-Command python -ErrorAction SilentlyContinue
    if (-not $py) { $py = Get-Command py -ErrorAction SilentlyContinue }
    if (-not $py) { Write-Host 'Logs not pruned: no python in PATH.' -ForegroundColor Yellow; return $null }
    # Windows PowerShell turns a redirected stderr line of a native command into an error under 'Stop'.
    $ErrorActionPreference = 'Continue'
    $text = @(& $py.Source -I $script @toolArgs --keep $keep --keep-days $days 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $result = $null
    foreach ($line in $text) {
        if ($line -like 'RESULT *') { $result = $line.Substring(7).Trim() } else { Write-Host $line }
    }
    if ($code -ne 0 -or -not $result) {
        Write-Host "Logs not pruned: logs_prune.py failed (exit $code); nothing was removed." -ForegroundColor Yellow
        return $null
    }
    return $result
}

# Sends the saved logs to the 'logs' branch of origin (LogsBranch in the config), one commit per push, under a folder
# per day, and moves them to logs\archived like -Pack does. The planner fetches that branch: no zip to attach. It is
# built with git plumbing on a temporary index, so neither the working tree nor the index of the source tree is touched,
# whatever branch or state it is in. The branch is a mailbox, not history: it can be deleted on the remote at any time.
function Invoke-PushLogs($cfg) {
    $out = Join-Path $cfg.Install 'logs'
    $items = @(Get-LogItems $out)
    if ($items.Count -eq 0) { Write-Host 'No logs to push (the ones already sent are in logs\archived).'; return }
    $dir = $cfg.Source
    $branch = if ($cfg.ContainsKey('LogsBranch') -and $cfg.LogsBranch) { $cfg.LogsBranch } else { 'logs' }
    # Native commands write progress to stderr; under 'Stop' Windows PowerShell can turn that into an error.
    $ErrorActionPreference = 'Continue'
    $parent = $null
    $remote = @(& git -C $dir ls-remote --heads origin $branch)
    if ($LASTEXITCODE -ne 0) { throw "git ls-remote failed: cannot reach origin from $dir." }
    if ($remote.Count -gt 0 -and "$($remote[0])".Trim()) {
        & git -C $dir fetch origin "+refs/heads/${branch}:refs/remotes/origin/$branch"
        if ($LASTEXITCODE -ne 0) { throw "git fetch of the $branch branch failed." }
        $parent = (& git -C $dir rev-parse --verify --quiet "refs/remotes/origin/$branch^{commit}")
        if ($LASTEXITCODE -ne 0 -or -not $parent) { throw "The $branch branch exists on origin but its commit was not found after the fetch." }
    }
    $index = Join-Path ([System.IO.Path]::GetTempPath()) ("vibeden-logs-index-{0}" -f [guid]::NewGuid().ToString('N'))
    $savedIndex = $env:GIT_INDEX_FILE
    $env:GIT_INDEX_FILE = $index
    $commit = $null
    try {
        if ($parent) { & git -C $dir read-tree $parent } else { & git -C $dir read-tree --empty }
        if ($LASTEXITCODE -ne 0) { throw 'git read-tree failed.' }
        foreach ($f in $items) {
            $day = if ($f.Name -match '^(\d{4})(\d{2})(\d{2})-') { "$($Matches[1])-$($Matches[2])-$($Matches[3])" } else { 'undated' }
            $blob = (& git -C $dir hash-object -w --no-filters -- $f.FullName)
            if ($LASTEXITCODE -ne 0 -or -not $blob) { throw "git hash-object failed for $($f.Name)." }
            & git -C $dir update-index --add --cacheinfo "100644,$blob,$day/$($f.Name)"
            if ($LASTEXITCODE -ne 0) { throw "git update-index failed for $($f.Name)." }
        }
        $tree = (& git -C $dir write-tree)
        if ($LASTEXITCODE -ne 0 -or -not $tree) { throw 'git write-tree failed.' }
        $runs = @($items | Where-Object { $_.Name -like '*.txt' }).Count
        $message = "logs: $runs run(s), $($items.Count) file(s)"
        # An identity of its own: commit-tree fails on a machine with no user.name, and these commits are not authored work.
        $identity = @('-c', 'user.name=vibeden-logs', '-c', 'user.email=logs@vibeden.invalid')
        if ($parent) { $commit = (& git @identity -C $dir commit-tree $tree -p $parent -m $message) }
        else { $commit = (& git @identity -C $dir commit-tree $tree -m $message) }
        if ($LASTEXITCODE -ne 0 -or -not $commit) { throw 'git commit-tree failed.' }
        # One push carries the new logs and the removal of the ones that no longer serve: the tool writes a commit
        # on top of this one (its own temporary index, no ref moved). The runs of the last 24 h all stay.
        $pruned = Invoke-LogsPrune $cfg @('branch', '--repo', $dir, '--rev', $commit)
        if ($pruned -like 'commit=*') { $commit = $pruned.Substring(7) }
        & git -C $dir push origin "${commit}:refs/heads/$branch"
        if ($LASTEXITCODE -ne 0) { throw "git push to the $branch branch failed (the logs stay in $out; -Pack still works)." }
    } finally {
        if ($null -eq $savedIndex) { Remove-Item Env:GIT_INDEX_FILE -ErrorAction SilentlyContinue } else { $env:GIT_INDEX_FILE = $savedIndex }
        Remove-Item $index -ErrorAction SilentlyContinue
    }
    $short = "$commit".Substring(0, 7)
    Write-Host "Pushed $($items.Count) files to origin/$branch as $short. Tell the planner: logs $short" -ForegroundColor Green
    # Only after the push: move what was sent to logs\archived, so the next push does not send the same logs again.
    $archived = Join-Path $out 'archived'
    New-Item -ItemType Directory -Force $archived | Out-Null
    $items | Move-Item -Destination $archived -Force
    Write-Host "Moved $($items.Count) files to $archived" -ForegroundColor Green
    $null = Invoke-LogsPrune $cfg @('folder', $archived)
}

function Invoke-Logs($cfg) {
    $out = Join-Path $cfg.Install 'logs'
    if (-not (Test-Path $out)) { Write-Host 'No saved logs yet.'; return }
    if ($Push) { Invoke-PushLogs $cfg; return }
    $files = Get-ChildItem $out -Filter '*.txt' | Sort-Object LastWriteTime
    if (-not $Pack) {
        $files | ForEach-Object { '{0}  {1,8:n0} KB' -f $_.Name, ($_.Length / 1KB) }
        return
    }
    if ($files.Count -eq 0) { Write-Host 'No logs to pack (the ones already packed are in logs\archived).'; return }
    $zip = Join-Path $cfg.Install ("vibeden-logs-{0}.zip" -f (Get-Date).ToString('yyyyMMdd-HHmmss'))
    $items = @(Get-ChildItem $out -File | Where-Object { $_.Name -like '*.txt' -or $_.Name -like '*.txt.info' -or $_.Name -like '*.txt.frametimes*.csv' })
    Compress-Archive -Path $items.FullName -DestinationPath $zip -ErrorAction Stop
    Write-Host "Packed $($files.Count) logs into $zip" -ForegroundColor Green
    # Only after the zip exists: move what was packed to logs\archived, so the next pack does not include the same logs again.
    $archived = Join-Path $out 'archived'
    New-Item -ItemType Directory -Force $archived | Out-Null
    $items | Move-Item -Destination $archived
    Write-Host "Moved $($items.Count) files to $archived" -ForegroundColor Green
    $null = Invoke-LogsPrune $cfg @('folder', $archived)
}

# ---------------------------------------------------------------------------------------------- misc

function Invoke-Update($cfg) {
    $dir = $cfg.Source
    & git -C $dir fetch origin $cfg.Branch
    if ($LASTEXITCODE -ne 0) { throw 'git fetch failed.' }
    & git -C $dir merge --ff-only "origin/$($cfg.Branch)"
    if ($LASTEXITCODE -ne 0) { throw "Cannot fast-forward $dir to origin/$($cfg.Branch) (local changes or divergence)." }
}

# Points the Pai tree at a chosen commit for the old arm of an A/B: fetch every branch of origin (a commit can live on
# dev or on tempo), then check it out detached. A tree with local changes is refused rather than overwritten.
function Invoke-UpdatePai($cfg, $commit) {
    $dir = Get-TreeDir $cfg 'Pai'
    if (-not (Test-Path $dir)) { throw "Pai tree $dir does not exist." }
    & git -C $dir fetch origin
    if ($LASTEXITCODE -ne 0) { throw 'git fetch failed in the Pai tree.' }
    if (-not $commit) {
        $commit = Read-Host "Commit for Pai (hash, tag or branch; Enter = origin/$($cfg.Branch))"
    }
    if (-not $commit) { $commit = "origin/$($cfg.Branch)" }
    $resolved = & git -C $dir rev-parse --verify --quiet "$commit^{commit}"
    if ($LASTEXITCODE -ne 0 -or -not $resolved) { throw "Commit '$commit' not found in the Pai tree after the fetch." }
    $dirty = & git -C $dir status --porcelain --untracked-files=no
    if ($dirty) { throw "The Pai tree $dir has local changes; commit or discard them first." }
    & git -C $dir checkout --detach $resolved
    if ($LASTEXITCODE -ne 0) { throw "git checkout $resolved failed in the Pai tree." }
    $subject = & git -C $dir log -1 --format='%h %s' $resolved
    Write-Host "Pai is at $subject" -ForegroundColor Cyan
}

function Show-Status($cfg) {
    Write-Host "Config: $($cfg.Path)"
    foreach ($tree in 'Main', 'Pai') {
        if ($tree -eq 'Pai' -and -not $cfg.ParentSource) { continue }
        $dir = Get-TreeDir $cfg $tree
        if (-not (Test-Path $dir)) { Write-Host "$tree : $dir (missing)" -ForegroundColor Yellow; continue }
        $git = Get-GitInfo $dir
        $exe = Join-Path $cfg.Install "$(Get-DeployedName $cfg $tree).exe"
        $deployed = '(not deployed)'
        if (Test-Path $exe) { $deployed = (Get-Item $exe).LastWriteTime.ToString('yyyy-MM-dd HH:mm') }
        Write-Host ("{0,-4}: {1} {2}{3}  [{4}]  deployed {5}" -f $tree, $git.Short, $git.Branch,
            $(if ($git.Dirty) { ' *' } else { '' }), $git.Subject, $deployed)
        $stale = Get-StaleDeployWarning $cfg $tree
        if ($stale) { Write-Host "WARNING: $stale" -ForegroundColor Red }
    }
    Write-Host "Install: $($cfg.Install)"
    Write-Host "Profiles (tracked: $($cfg['TrackedProfilesPath'])):"
    $i = 0
    foreach ($p in (Get-ProfileNames $cfg)) {
        $i++
        $vars = $cfg.Profiles[$p]
        $text = ($vars.Keys | Sort-Object | ForEach-Object { "$_=$($vars[$_])" }) -join ' '
        if (-not $text) { $text = '(no variables)' }
        Write-Host ("  {0,2}) {1,-12} {2}" -f $i, $p, $text)
    }
    Show-Staleness $cfg
}

# This script usually lives outside the tree (a copy that survives checkouts), so it does not follow the repository
# by itself: say when the tree has a different one. The profiles need no such note: Get-Config reads them from the tree.
function Show-Staleness($cfg) {
    $treeTools = Join-Path $cfg.Source 'tools\windows'
    $treeScript = Join-Path $treeTools 'vibeden.ps1'
    if ((Test-Path $treeScript) -and $PSCommandPath -and
        ((Get-Item $treeScript).FullName -ne (Get-Item $PSCommandPath).FullName) -and
        ((Get-FileHash $treeScript).Hash -ne (Get-FileHash $PSCommandPath).Hash)) {
        Write-Host "NOTE: this script differs from $treeScript; copy it over $PSCommandPath to get the current one." -ForegroundColor Yellow
    }
}

# The menu's profile prompt: anything Resolve-ProfileSpec takes, or r<n> for a recent custom spec listed above it.
function Read-ProfileChoice($cfg) {
    $recent = @(Get-RecentSpecs $cfg)
    if ($recent.Count -gt 0) {
        Write-Host 'Recent custom runs:'
        for ($i = 0; $i -lt $recent.Count; $i++) { Write-Host ("  r{0}) {1}" -f ($i + 1), $recent[$i]) }
    }
    Write-Host "Profile: a number or name; several to compose (medio combo); NAME=value pairs (base EDEN_POLICY=x=y); r<n>. Enter = $DefaultProfile."
    $answer = "$(Read-Host 'Profile')".Trim()
    if ($answer -match '^r(\d{1,2})$') {
        $n = [int]$Matches[1]
        if ($n -lt 1 -or $n -gt $recent.Count) { throw "No recent spec r$n." }
        return $recent[$n - 1]
    }
    return $answer
}

# The menu's custom prompt: the variables typed as they are, without the profile list (Resolve-ProfileSpec still
# accepts profile names in it, so "base EDEN_POLICY=..." works here too). r<n> picks a recent one.
function Read-CustomSpec($cfg) {
    $recent = @(Get-RecentSpecs $cfg)
    for ($i = 0; $i -lt $recent.Count; $i++) { Write-Host ("  r{0}) {1}" -f ($i + 1), $recent[$i]) }
    $answer = "$(Read-Host 'Custom')".Trim()
    if ($answer -match '^r(\d{1,2})$') {
        $n = [int]$Matches[1]
        if ($n -lt 1 -or $n -gt $recent.Count) { throw "No recent spec r$n." }
        return $recent[$n - 1]
    }
    return $answer
}

function Show-Menu($cfg) {
    while ($true) {
        Write-Host ''
        Show-Status $cfg
        Write-Host ''
        Write-Host ' 1) all (update + build + deploy)   2) build + deploy   3) build + deploy Pai'
        Write-Host ' 4) run a profile                   4p) run a profile on Pai (the old build)'
        Write-Host ' c) custom run (NAME=value;...)     cp) custom run on Pai'
        Write-Host ' 6) list logs                       7) pack logs to send     p) push logs to origin (no zip)'
        Write-Host ' 8) build and run the tests (filter: Enter for the default)'
        Write-Host ' 9) Pai: fetch + choose a commit + build + deploy                        0) exit'
        $choice = Read-Host 'Choice'
        try {
            switch ($choice) {
                '1' { Invoke-Update $cfg; Invoke-Build $cfg 'Main'; Invoke-Deploy $cfg 'Main' }
                '2' { Invoke-Build $cfg 'Main'; Invoke-Deploy $cfg 'Main' }
                '3' { Invoke-Build $cfg 'Pai'; Invoke-Deploy $cfg 'Pai' }
                '4' { Invoke-Run $cfg 'Main' (Read-ProfileChoice $cfg) }
                '4p' { Invoke-Run $cfg 'Pai' (Read-ProfileChoice $cfg) }
                # 5 ran the Pai tree and was typed by mistake for 4: it only says where that went.
                '5' { Write-Host 'Nothing run: the Pai tree is 4p now (4 runs the main tree).' -ForegroundColor Yellow }
                'c' { Invoke-Run $cfg 'Main' (Read-CustomSpec $cfg) }
                'cp' { Invoke-Run $cfg 'Pai' (Read-CustomSpec $cfg) }
                '6' { $script:Pack = $false; Invoke-Logs $cfg }
                '7' { $script:Pack = $true; Invoke-Logs $cfg }
                'p' { Invoke-PushLogs $cfg }
                '8' { Invoke-Tests $cfg 'Main' (Read-Host 'Filter (Enter = default)') }
                '9' { Invoke-UpdatePai $cfg ''; Invoke-Build $cfg 'Pai'; Invoke-Deploy $cfg 'Pai' }
                '0' { return }
                default { Write-Host 'Unknown choice.' }
            }
        } catch {
            Write-Host "Error: $($_.Exception.Message)" -ForegroundColor Red
            # The status redraw would scroll the error away; a failed build keeps the old executable deployed.
            [void](Read-Host 'Press Enter to continue')
        }
    }
}

# ---------------------------------------------------------------------------------------------- main

$cfg = Get-Config
if ($Clang) {
    if ($Action -notin 'build', 'deploy', 'run') { throw "-Clang works with build, deploy and run only (not '$Action')." }
    if ($Tree -ne 'Main') { throw '-Clang works on the main tree only.' }
    if ($Pgo -ne 'Off') { throw '-Clang and -Pgo do not combine: the PGO build is MSVC only.' }
}
if ($DebugServer -and $Action -ne 'run') { throw "-DebugServer works with run only (not '$Action')." }
if ($Pgo -ne 'Off') {
    if ($Action -notin 'build', 'deploy', 'run') { throw "-Pgo works with build, deploy and run only (not '$Action')." }
    if ($Tree -ne 'Main') { throw '-Pgo works on the main tree only.' }
}
switch ($Action) {
    'menu' { Show-Menu $cfg }
    'status' { Show-Status $cfg }
    'update' { Invoke-Update $cfg }
    'configure' { Invoke-Configure $cfg $Tree }
    'build' { Invoke-Build $cfg $Tree }
    'deploy' { Invoke-Deploy $cfg $Tree }
    'all' { if ($Tree -eq 'Main') { Invoke-Update $cfg }; Invoke-Build $cfg $Tree; Invoke-Deploy $cfg $Tree }
    'pai' { Invoke-UpdatePai $cfg $Commit; Invoke-Build $cfg 'Pai'; Invoke-Deploy $cfg 'Pai' }
    'run' { Invoke-Run $cfg $Tree $Profile }
    'logs' { Invoke-Logs $cfg }
    'tests' {
        # An explicit exit code, whatever the host does with an uncaught error: 1 when the tests (or their build) fail.
        try { Invoke-Tests $cfg $Tree $Filter }
        catch { Write-Host "Error: $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
    }
}
