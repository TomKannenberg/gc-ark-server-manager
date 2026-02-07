$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$dataDir  = Join-Path $repoRoot 'data'
New-Item -ItemType Directory -Force -Path $dataDir | Out-Null

$rawPath = Join-Path $repoRoot 'creature_ids.wikitext'
$tsvPath = Join-Path $dataDir 'creature_ids.tsv'
$txtPath = Join-Path $dataDir 'creature_ids.txt'

Write-Host "Fetching Creature IDs wikitext..."
$resp = Invoke-WebRequest -UseBasicParsing 'https://ark.wiki.gg/api.php?action=parse&page=Creature_IDs&prop=wikitext&format=json' | ConvertFrom-Json
$wt   = $resp.parse.wikitext.'*'
Set-Content -Path $rawPath -Value $wt -Encoding ASCII

# Parse template: {{Id creature|Name|Category|NameTag|EntityID|BlueprintPath}}
$pattern = '{{Id creature\|([^|]+)\|([^|]+)\|([^|]+)\|([^|]+)\|([^}]+)}}'
$records = [System.Collections.Generic.List[object]]::new()
foreach ($m in [regex]::Matches($wt, $pattern)) {
    $records.Add([pscustomobject]@{
        Name          = $m.Groups[1].Value
        Category      = $m.Groups[2].Value
        NameTag       = $m.Groups[3].Value
        EntityID      = $m.Groups[4].Value
        BlueprintPath = $m.Groups[5].Value
    })
}

# Write TSV and TXT (tab-delimited for easy parsing)
$header = "Name`tCategory`tNameTag`tEntityID`tBlueprintPath"
$lines = $records | Sort-Object Name | ForEach-Object {
    "$($_.Name)`t$($_.Category)`t$($_.NameTag)`t$($_.EntityID)`t$($_.BlueprintPath)"
}
$output = @($header) + $lines
Set-Content -Path $tsvPath -Value $output -Encoding ASCII
Set-Content -Path $txtPath -Value $output -Encoding ASCII

Write-Host "Saved raw wikitext to $rawPath"
Write-Host "Saved TSV to $tsvPath"
