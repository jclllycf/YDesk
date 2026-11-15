$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ProjectEnvironment.ps1')
$taskRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$taskLock = Get-Content -LiteralPath (Join-Path $taskRoot 'src/YDesktop.Host/packages.lock.json') -Raw | ConvertFrom-Json
$taskSeen = @{}
$taskItems = @()
foreach ($taskTarget in $taskLock.dependencies.PSObject.Properties) {
    foreach ($taskPackage in $taskTarget.Value.PSObject.Properties) {
        if (-not $taskPackage.Value.resolved) { continue }
        $taskId = $taskPackage.Name
        $taskVersion = $taskPackage.Value.resolved
        $taskKey = $taskId.ToLowerInvariant() + '/' + $taskVersion
        if ($taskSeen.ContainsKey($taskKey)) { continue }
        $taskSeen[$taskKey] = $true
        $taskPackageDirectory = Join-Path $taskRoot ('.packages/' + $taskKey)
        $taskNupkg = Join-Path $taskPackageDirectory ($taskId.ToLowerInvariant()+'.'+$taskVersion+'.nupkg')
        $taskHashBytes = [Security.Cryptography.SHA512]::HashData([IO.File]::ReadAllBytes($taskNupkg))
        $taskActualHash = [Convert]::ToBase64String($taskHashBytes)
        # NuGet content hashes exclude signing metadata; a signed .nupkg's physical file hash is different.
        $taskCachedFileHash = (Get-Content -LiteralPath ($taskNupkg+'.sha512') -Raw).Trim()
        if ($taskActualHash -ne $taskCachedFileHash) { throw "Package file hash mismatch: $taskId $taskVersion" }
        $taskVerification = @(& $script:ProjectDotnet nuget verify $taskNupkg --all --configfile (Join-Path $taskRoot 'NuGet.Config') 2>&1)
        $taskVerification | Add-Content -LiteralPath (Join-Path $taskRoot '.artifacts/logs/dependency-verify.txt')
        if ($LASTEXITCODE -ne 0) { throw "NuGet signature verification failed: $taskId $taskVersion" }
        $taskContentMatch = [regex]::Match(($taskVerification -join [Environment]::NewLine),'(?m)^Content hash:\s*(\S+)')
        if (-not $taskContentMatch.Success -or $taskContentMatch.Groups[1].Value -ne $taskPackage.Value.contentHash) {
            throw "Verified NuGet content hash differs from lock: $taskId $taskVersion"
        }
        [xml]$taskSpec = Get-Content -LiteralPath (Join-Path $taskPackageDirectory ($taskId.ToLowerInvariant()+'.nuspec')) -Raw
        $taskMetadata = $taskSpec.SelectSingleNode("/*[local-name()='package']/*[local-name()='metadata']")
        $taskLicenseNode = $taskMetadata.SelectSingleNode("*[local-name()='license']")
        $taskLicenseUrlNode = $taskMetadata.SelectSingleNode("*[local-name()='licenseUrl']")
        $taskLicense = if ($taskLicenseNode) { $taskLicenseNode.InnerText } elseif ($taskLicenseUrlNode) { $taskLicenseUrlNode.InnerText } else { 'Not declared in nuspec' }
        $taskNotices = @(Get-ChildItem -LiteralPath $taskPackageDirectory -File | Where-Object { $_.Name -match '^(license|notice|third.?party)' } | ForEach-Object {
            [ordered]@{file=[IO.Path]::GetRelativePath($taskRoot,$_.FullName);sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}
        })
        $taskItems += [ordered]@{
            id=$taskId; version=$taskVersion; relationship=$taskPackage.Value.type
            source=('https://api.nuget.org/v3-flatcontainer/'+$taskKey+'/'+$taskId.ToLowerInvariant()+'.'+$taskVersion+'.nupkg')
            nupkgFileHashSha512=$taskActualHash; contentHash=$taskContentMatch.Groups[1].Value
            hashMatchesLock=$true; signatureVerification='passed: dotnet nuget verify --all'
            licenseDeclaration=$taskLicense; localNoticeFiles=$taskNotices
            publicRedistributionReview='pending'; loadedFeatureClaim='Package presence does not mean its optional features are used.'
        }
    }
}
$taskOutput = Join-Path $taskRoot 'DEPENDENCIES'
New-Item -ItemType Directory -Path $taskOutput -Force | Out-Null
[ordered]@{
    schemaVersion=1; stage='M1-R1 local prototype'; sdk='10.0.403'; target='net10.0-windows10.0.26100.0/win-x64'
    checkedAtUtc=[DateTimeOffset]::UtcNow.ToString('o'); check='Physical archive SHA512, NuGet signature verification and verified signature-normalized content hash against lock data'
    packages=$taskItems
} | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $taskOutput 'nuget-manifest.json') -Encoding utf8
"DEPENDENCY_HASHES_OK: $($taskItems.Count) unique locked packages."
