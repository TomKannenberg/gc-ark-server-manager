$ErrorActionPreference = 'Stop'

# Paths
$repoRoot = Split-Path -Parent $PSScriptRoot
$wtPath   = Join-Path $repoRoot 'server_config.wikitext'

if (-not (Test-Path $wtPath)) {
    Write-Error "Missing wikitext source at $wtPath. Run the fetch step first."
}

# Ensure output dirs
$todoRoot = Join-Path $repoRoot 'todo'
New-Item -ItemType Directory -Force -Path $todoRoot | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $todoRoot 'gameusersettings') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $todoRoot 'gameini') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $repoRoot 'data/desc') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $repoRoot 'data/refs') | Out-Null
$unhandledRefs = @{}
# Blacklist refs we intentionally ignore (no mapping, no warning)
$refBlacklist = @(
    '179.0','77.0','PvE','PvP','242.0','246.0','356.3',
    '173.0','178.0','181.0','182.0','185.0','188.0','188.2','190.0','191.0',
    '201.0','206.0','207.0','211.0','212.1','216.0','222.0','222.3','224.0',
    '241.5','242.3','243.0','245.0','245.987','245.986','247.0','247.93','247.95','247.999',
    '252.1','252.4','252.5','252.83','253.92','253.95','254.7','254.93','254.944','255.0','256.0','256.3',
    '258.3','259.0','260.0','265.0','265.16','271.17','273.691','275.0','278.0',
    '291.100','293.100','295.102','306.53','306.79','307.56','309.53','310.11','311.78','312.65','312.73','313.5','314.3',
    '346.12','349.1','349.27','357.12','68.5','34.49'
)
$unhandledRefs = @{}
$existingProgress = @{}

# Helper: resolve context stack to output file path
function Resolve-PathForContext {
    param([string[]]$ContextStack)
    $ctx = $ContextStack -join '/'

    switch -Wildcard ($ctx) {
        'command line*'                                      { return 'todo/command-line.md' }
        '*[[]/Script/Engine.GameSession[]]*'                 { return 'todo/gameusersettings/engine-gamesession.md' }
        '*[[]Ragnarok[]]*'                                   { return 'todo/gameusersettings/ragnarok.md' }
        '*[[]MultiHome[]]*'                                  { return 'todo/gameusersettings/multihome.md' }
        'GameUserSettings.ini/[[]ServerSettings[]]*'         { return 'todo/gameusersettings/serversettings.md' }
        'GameUserSettings.ini/[[]SessionSettings[]]*'        { return 'todo/gameusersettings/sessionsettings.md' }
        'Game.ini*'                                          { return 'todo/gameini/game.ini.md' }
        '*DynamicConfig*'                                    { return 'todo/dynamicconfig.md' }
        default                                              { return $null }
    }
}

# Storage for collected variables
$varsByFile = @{}
function Sanitize-Name {
    param([string]$Name)
    if (-not $Name) { return 'unknown' }
    $clean = $Name -replace '[^A-Za-z0-9._-]', '_'
    return $clean.Trim('_')
}
function Load-ExistingProgress {
    param([string]$TodoRoot)
    $map = @{}
    if (-not (Test-Path $TodoRoot)) { return $map }
    Get-ChildItem -Path $TodoRoot -Recurse -Filter *.md | Where-Object { $_.Name -ne 'overview.md' } | ForEach-Object {
        $rel = $_.FullName.Substring($repoRoot.Length + 1) -replace '\\','/'
        Get-Content $_.FullName | ForEach-Object {
            if ($_ -match '^- \[ \] (\d+)%\s+(.+?)(\s+\(.+\))?$') {
                $pct = [int]$matches[1]
                $name = $matches[2].Trim()
                $key = "$rel|$name"
                $map[$key] = $pct
            }
        }
    }
    return $map
}
function Append-SeeRefs {
    param(
        [string]$Text,
        [hashtable]$Unhandled
    )
    if (-not $Text) { return $Text }
    $refs = @()
    $seePatternFullLine = 'See\s+\[\[[^\]]+\]\][^\n]*'
    $seePatternShort = 'See\s+\[\[[^\]]+\]\]'
    foreach ($m in [regex]::Matches($Text, '\[\[([^\]]+)\]\]')) {
        $target = $m.Groups[1].Value
        $handled = $false
        if ($refBlacklist -contains $target) { $handled = $true }
        if ($target -match 'Creature IDs') { $handled = $true }
        if ($target -match 'DinoClassDamageMultipliers' -or $target -match 'DinoClassResistanceMultipliers') { $handled = $true }
        if ($target -match 'GameUserSettings\.ini') { $handled = $true }
        if ($target -match 'Cross-ARK Data Transfer') { $handled = $true }
        if (-not $handled -and $Unhandled -ne $null) {
            if (-not $Unhandled.ContainsKey($target)) { $Unhandled[$target] = 0 }
            $Unhandled[$target]++
        }
    }
    $seeMatches = [regex]::Matches($Text, $seePatternShort)
    if ($seeMatches.Count -gt 0) {
        $refs += $seeMatches | ForEach-Object { $_.Value.Trim() }
        # remove inline see references from main text
        $Text = [regex]::Replace($Text, $seePatternFullLine, '').Trim()
    }
    if ($Text -match '\[\[Creature IDs[^\]]*\]\]') {
        $refs += 'See [[Creature IDs]]'
    }
    if ($refs.Count -gt 0) {
        $refs = $refs | ForEach-Object {
            if ($_ -match 'DinoClassDamageMultipliers' -or $_ -match 'DinoClassResistanceMultipliers') {
                return "$_ (data/refs/creature_stats_related.tsv)"
            }
            if ($_ -match 'Creature IDs') {
                return "$_ (data/creature_ids.tsv)"
            }
            return $_
        }
        $unique = $refs | Select-Object -Unique
        $Text = $Text.TrimEnd() + "`n`n" + ($unique -join "`n")
    }
    return $Text
}
function Add-Var {
    param([string]$Path, [string]$Name, [string]$Desc)
    if (-not $Path -or -not $Name) { return }
    if (-not $varsByFile.ContainsKey($Path)) { $varsByFile[$Path] = New-Object 'System.Collections.Generic.List[object]' }
    $varsByFile[$Path].Add([PSCustomObject]@{
        Name = $Name
        Desc = $Desc
    })
    if ($Desc -and $Desc -match 'Cross-ARK Data Transfer') {
        $sectionKey = [System.IO.Path]::GetFileNameWithoutExtension($Path)
        $descPathRel = "data/desc/$sectionKey/$((Sanitize-Name $Name)).md"
        $crossArkList.Add([pscustomobject]@{
            Name = $Name
            DescPath = $descPathRel
        })
    }
}

$stack   = New-Object System.Collections.Generic.List[string]
$lines   = Get-Content $wtPath
$inVar   = $false
$varName = $null
$varDesc = $null
$collectingInfo = $false
$braceDepth = 0
$creatureStats = @{}
$pendingStats = New-Object System.Collections.Generic.List[object]
$crossArkList = New-Object System.Collections.Generic.List[object]
$existingProgress = Load-ExistingProgress -TodoRoot $todoRoot

foreach ($line in $lines) {
    if ($line -match '<!--start of (.+?)-->') {
        $section = $matches[1]
        # Reset stack when a new top-level section begins
        if ($section -in @('command line','GameUserSettings.ini','Game.ini')) {
            $stack.Clear()
        }
        # Avoid accumulating duplicate unmatched subsections (e.g. MultiHome)
        if ($section -eq '[MultiHome]') {
            while ($stack.Contains('[MultiHome]')) {
                [void]$stack.Remove('[MultiHome]')
            }
        }
        $stack.Add($section)
        continue
    }
    if ($line -match '<!--end of (.+?)-->') {
        if ($stack.Count -gt 0) { $stack.RemoveAt($stack.Count - 1) }
        continue
    }
    if ($line -match '^== DynamicConfig ==') {
        if (-not $stack.Contains('DynamicConfig')) { $stack.Add('DynamicConfig') }
        continue
    }

    # Creature stats related block capture
    if ($line -match '^\s*(DinoClassDamageMultipliers=.*<string>.*|TamedDinoClassDamageMultipliers=.*<string>.*|DinoClassResistanceMultipliers=.*<string>.*|TamedDinoClassResistanceMultipliers=.*<string>.*)$') {
        $sig = $matches[1].Trim()
        $name = $sig.Split('=')[0]
        $obj = [pscustomobject]@{ Name = $name; Signature = $sig; Desc = $null }
        $pendingStats.Add($obj)
        $creatureStats[$name] = $obj
        continue
    }
    if ($pendingStats.Count -gt 0 -and -not [string]::IsNullOrWhiteSpace($line)) {
        if ($line -match '^Arguments:') { continue }
        if ($line -match '^\{\|') { continue }
        if ($line -match '^\|') { continue }
        $desc = $line.Trim()
        foreach ($obj in $pendingStats) {
            $obj.Desc = $desc
        }
        $pendingStats.Clear()
    }

    if ($line -match '^{{Server config variable') {
        $inVar = $true
        $varName = $null
        $varDesc = $null
        $collectingInfo = $false
        $braceDepth = 1
        continue
    }
    if ($inVar -and $line -match '^\| name\s*=\s*(.+)$') {
        $varName = $matches[1].Trim()
    }
    if ($inVar -and $line -match '^\| info\s*=\s*(.*)$') {
        $collectingInfo = $true
        $varDesc = $matches[1].Trim()
        continue
    }
    if ($inVar -and -not $collectingInfo -and $line -match '^\|\s*(?!\w+\s*=)(.+)$') {
        $text = $matches[1].Trim()
        if ($text) {
            if ($varDesc) { $varDesc += "`n$text" } else { $varDesc = $text }
        }
    }
    if ($inVar -and $collectingInfo) {
        if ($line -match '^\| \w') {
            $collectingInfo = $false
        } else {
            $varDesc += "`n" + $line.Trim()
        }
    }
    if ($inVar) {
        $braceDepth += ([regex]::Matches($line, '{{')).Count
        $braceDepth -= ([regex]::Matches($line, '}}')).Count
        if ($braceDepth -le 0) {
            $path = Resolve-PathForContext -ContextStack $stack
            Add-Var -Path $path -Name $varName -Desc $varDesc
            $inVar   = $false
            $varName = $null
            $varDesc = $null
            $collectingInfo = $false
            $braceDepth = 0
        }
        continue
    }

    # MultiHome section uses a simple table; grab the option name manually
    if (($stack -join '/') -like 'GameUserSettings.ini/[[]MultiHome[]]*') {
        if ($line -match '^[|]\s*<code>\s*([^<\s|]+)[^|]*\|\|\s*[^|]*\|\|\s*([^|]+)\|\|') {
            $mhName = $matches[1].Trim()
            $mhDesc = $matches[2].Trim()
            $path = Resolve-PathForContext -ContextStack $stack
            Add-Var -Path $path -Name $mhName -Desc $mhDesc
        }
    }
}

# Ensure MultiHome section is present even though the wiki section lacks end markers
$mhPath = 'todo/gameusersettings/multihome.md'
if (-not $varsByFile.ContainsKey($mhPath)) {
    $varsByFile[$mhPath] = New-Object 'System.Collections.Generic.List[object]'
    $varsByFile[$mhPath].Add([PSCustomObject]@{ Name = 'MultiHome'; Desc = 'If True, enables multihoming. MultiHome IP must be specified in SessionSettings or command line as well.' })
}

# Write TODO files
foreach ($kvp in $varsByFile.GetEnumerator()) {
    $outPath = Join-Path $repoRoot $kvp.Key
    $outDir  = Split-Path $outPath -Parent
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
    # Desc folder per section
    $sectionKey = [System.IO.Path]::GetFileNameWithoutExtension($kvp.Key)
    $descDir = Join-Path $repoRoot ("data/desc/$sectionKey")
    New-Item -ItemType Directory -Force -Path $descDir | Out-Null

    $linesOut = $kvp.Value | ForEach-Object {
        $cleanName = Sanitize-Name $_.Name
        $descPathRel = "data/desc/$sectionKey/$cleanName.md"
        $descPathAbs = Join-Path $repoRoot $descPathRel
        $descText = if ($_.Desc) { $_.Desc } else { 'No description scraped.' }
        $descText = Append-SeeRefs -Text $descText -Unhandled $unhandledRefs
        $descContent = @($_.Name, '', $descText) -join "`n"
        Set-Content -Path $descPathAbs -Value $descContent -Encoding ASCII
        $key = "$($kvp.Key)|$($_.Name)"
        $pct = 0
        if ($existingProgress.ContainsKey($key)) { $pct = $existingProgress[$key] }
        "- [ ] $pct% $($_.Name) ($descPathRel)"
    }
    if ($linesOut.Count -eq 0) { $linesOut = @('# No entries found') }
    Set-Content -Path $outPath -Value $linesOut -Encoding ASCII
}

# Overview file
$overviewLines = $varsByFile.Keys | Sort-Object | ForEach-Object { "- [ ] 0% $_" }
Set-Content -Path (Join-Path $repoRoot 'todo/overview.md') -Value $overviewLines -Encoding ASCII

# Creature stats related TSV
if ($creatureStats.Count -gt 0) {
    $statsPath = Join-Path $repoRoot 'data/refs/creature_stats_related.tsv'
    $header = "Setting`tSignature`tDescription"
    $linesOut = $creatureStats.Values | ForEach-Object {
        "$($_.Name)`t$($_.Signature)`t$($_.Desc)"
    }
    $all = @($header) + $linesOut
    Set-Content -Path $statsPath -Value $all -Encoding ASCII
}

# GameUserSettings aggregate TSV
$gusEntries = @()
foreach ($kvp in $varsByFile.GetEnumerator()) {
    if ($kvp.Key -like 'todo/gameusersettings/*') {
        $sectionKey = [System.IO.Path]::GetFileNameWithoutExtension($kvp.Key)
        foreach ($item in $kvp.Value) {
            $descRel = "data/desc/$sectionKey/$((Sanitize-Name $item.Name)).md"
            $gusEntries += [pscustomobject]@{
                Name = $item.Name
                Section = $sectionKey
                DescPath = $descRel
            }
        }
    }
}
if ($gusEntries.Count -gt 0) {
    $gusPath = Join-Path $repoRoot 'data/refs/gameusersettings_all.tsv'
    $gusHeader = "Name`tSection`tDescPath"
    $gusLines = $gusEntries | Sort-Object Section, Name | ForEach-Object {
        "$($_.Name)`t$($_.Section)`t$($_.DescPath)"
    }
    $gusAll = @($gusHeader) + $gusLines
    Set-Content -Path $gusPath -Value $gusAll -Encoding ASCII
}

# Cross-ARK Data Transfer TSV (from descriptions referencing it)
if ($crossArkList.Count -gt 0) {
    $caPath = Join-Path $repoRoot 'data/refs/cross_ark_data_transfer.tsv'
    $caHeader = "Name`tDescPath"
    $caLines = $crossArkList | Sort-Object Name -Unique | ForEach-Object {
        "$($_.Name)`t$($_.DescPath)"
    }
    $caAll = @($caHeader) + $caLines
    Set-Content -Path $caPath -Value $caAll -Encoding ASCII
}

Write-Host "Generated TODO files for $($varsByFile.Count) sections."
# Unhandled refs reporting (disabled for now; keep for future use)
# if ($unhandledRefs.Count -gt 0) {
#     Write-Host "Unhandled wiki refs (map as needed):"
#     $unhandledRefs.GetEnumerator() | Sort-Object Value -Descending | ForEach-Object {
#         Write-Host (" - {0} : {1}" -f $_.Key, $_.Value)
#     }
# } else {
#     Write-Host "No unhandled wiki refs."
# }
