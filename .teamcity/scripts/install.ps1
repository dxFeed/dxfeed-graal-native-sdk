function Invoke-DownloadWithProgress
{
  param(
    [Parameter(Mandatory = $true)][string]$Uri,
    [Parameter(Mandatory = $true)][string]$OutFile
  )

  $request = [System.Net.HttpWebRequest]::Create($Uri)
  $response = $request.GetResponse()
  $totalBytes = $response.ContentLength
  $responseStream = $response.GetResponseStream()
  $fileStream = [System.IO.File]::Create($OutFile)

  $buffer = New-Object byte[] 1MB
  $totalRead = 0L
  $lastPercent = -5

  try
  {
    while (($read = $responseStream.Read($buffer, 0, $buffer.Length)) -gt 0)
    {
      $fileStream.Write($buffer, 0, $read)
      $totalRead += $read

      if ($totalBytes -gt 0)
      {
        $percent = [math]::Floor(($totalRead / $totalBytes) * 100)
        if ($percent -ge $lastPercent + 5)
        {
          Write-Host ("Downloaded {0:N0} MB / {1:N0} MB ({2}%)" -f ($totalRead / 1MB), ($totalBytes / 1MB), $percent)
          $lastPercent = $percent
        }
      }
      else
      {
        Write-Host ("Downloaded {0:N0} MB" -f ($totalRead / 1MB))
      }
    }
  }
  finally
  {
    $fileStream.Close()
    $responseStream.Close()
    $response.Close()
  }
}

function Install-Maven
{
  param (
    [Parameter(Mandatory = $true)]
    [string]$Version,
    [Parameter(Mandatory = $true)]
    [string]$InstallPath
  )

  Write-Host "Starting Maven installation with parameters:"
  Write-Host "Version: $Version"
  Write-Host "Install path: $InstallPath"

  # archive.apache.org keeps every released version forever, unlike dlcdn.apache.org,
  # which only hosts the single latest patch release of each minor line.
  $BaseUrl = "https://archive.apache.org/dist/maven"
  $DownloadUrl = "$BaseUrl/maven-$($Version.Substring(0, 1))/$Version/binaries/apache-maven-$Version-bin.tar.gz"

  Write-Host "Download URL: $DownloadUrl"

  if (-not (Test-Path -Path $InstallPath))
  {
    New-Item -ItemType Directory -Path $InstallPath | Out-Null
  }

  Invoke-DownloadWithProgress -Uri $DownloadUrl -OutFile "$($InstallPath)\maven.tar.gz"
  tar -xzf "$($InstallPath)\maven.tar.gz" -C $InstallPath --strip-components=1
  Remove-Item "$($InstallPath)\maven.tar.gz"
}

function Install-GraalVM
{
  param (
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$Platform,
    [Parameter(Mandatory = $true)][string]$InstallPath
  )

  $ErrorActionPreference = 'Stop'
  $BaseUrl = "https://github.com/graalvm/graalvm-ce-builds/releases/download"

  $PlatformOS, $PlatformArch = $Platform -split '-', 2

  $FileExtension = "tar.gz"
  $VersionTag = ""
  $DistributionTag = ""
  $OSTag = ""
  $ArchTag = ""
  $Suffix = ""

  if ($Version -match "^java")
  {
    if ($Version -match "(\d+\.\d+\.\d+)$")
    {
      $ReleaseTag = $Matches[1]
      $VersionTag = "vm-$ReleaseTag"
    }
    else
    {
      Write-Error "Cannot extract release tag from version string"
    }

    if ($Version -match "java(\d+)")
    {
      $JavaVersion = $Matches[1]
      $DistributionTag = "graalvm-ce-java$JavaVersion"
    }

    switch ($PlatformOS.ToLower())
    {
      "linux" { $OSTag = "-linux" }
      "macos" { $OSTag = "-darwin" }
      "osx"   { $OSTag = "-darwin" }
      "win"   { $OSTag = "-windows"; $FileExtension = "zip" }
      default { throw "Unknown OS tag '$PlatformOS'" }
    }

    switch ($PlatformArch.ToLower())
    {
      "x64"     { $ArchTag = "-amd64" }
      "amd64"   { $ArchTag = "-amd64" }
      "arm64"   { $ArchTag = "-aarch64" }
      "aarch64" { $ArchTag = "-aarch64" }
      default   { throw "Unknown arch '$PlatformArch'" }
    }

    $Suffix = "-$ReleaseTag.$FileExtension"
  }
  # Since GraalVM 25, in addition to the JDK-aligned releases (jdk-25.0.2), there are
  # Innovation releases identified by the graal version, for example, graal-25.6.5.1,
  # which is GraalVM 25 Innovation 6 based on JDK 25.0.5.1 (artifacts are named jdk-25i6-25.0.5.1).
  # The "oracle-" prefix selects Oracle GraalVM (GFTC license) instead of GraalVM Community,
  # for example, oracle-jdk-25.0.4 or oracle-graal-25.6.5.1.
  elseif ($Version -match "^(?<vendor>oracle-)?(?<kind>jdk|graal)-(?<number>.+)$")
  {
    $IsOracle = [bool]$Matches.vendor
    $Kind = $Matches.kind
    $Number = $Matches.number

    if ($Kind -eq "graal")
    {
      if ($Number -notmatch "^(?<major>\d+)\.(?<innovation>\d+)\.(?<update>.+)$")
      {
        throw "Invalid GraalVM version format: '$Version'. Expected graal-<major>.<innovation>.<jdk_update>"
      }
      $Major = $Matches.major
      $JdkTag = "$($Major)i$($Matches.innovation)-$Major.0.$($Matches.update)"
    }
    else
    {
      $Major = $Number.Split('.')[0]
      $JdkTag = $Number
    }

    if (-not $IsOracle)
    {
      $VersionTag = "$Kind-$Number"
      $DistributionTag = "graalvm-community-jdk-$JdkTag"
    }
    elseif ($Kind -eq "graal")
    {
      $BaseUrl = "https://gds.oracle.com/download/graal"
      $VersionTag = "$($JdkTag.Split('-')[0])/archive"
      $DistributionTag = "graalvm-jdk-$JdkTag"
    }
    else
    {
      $BaseUrl = "https://download.oracle.com/graalvm"
      $VersionTag = "$Major/archive"
      $DistributionTag = "graalvm-jdk-$JdkTag"
    }

    switch ($PlatformOS.ToLower())
    {
      "linux" { $OSTag = "_linux" }
      "osx"   { $OSTag = "_macos" }
      "win"   { $OSTag = "_windows"; $FileExtension = "zip" }
      default { throw "Unknown OS tag '$PlatformOS'" }
    }

    switch ($PlatformArch.ToLower())
    {
      "x64"     { $ArchTag = "-x64" }
      "amd64"   { $ArchTag = "-x64" }
      "arm64"   { $ArchTag = "-aarch64" }
      "aarch64" { $ArchTag = "-aarch64" }
      default   { throw "Unknown arch '$PlatformArch'" }
    }

    $Suffix = "_bin.$FileExtension"
  }
  else
  {
    Write-Error "Invalid GraalVM version format: '$Version'. Allowed formats:
        java<java_version>-<version> (legacy format)
        jdk-<jdk_version>
        graal-<graal_version> (innovation releases)
        oracle-jdk-<jdk_version> or oracle-graal-<graal_version> (Oracle GraalVM)"
  }

  New-Item -ItemType Directory -Force -Path $InstallPath | Out-Null
  $DownloadUrl = "$BaseUrl/$VersionTag/$DistributionTag$OSTag$ArchTag$Suffix"

  Write-Host "Downloading from $DownloadUrl"
  $TempFile = "$([System.IO.Path]::GetTempFileName()).$FileExtension"
  Write-Host "Temp file name: $TempFile"
  Invoke-DownloadWithProgress -Uri $DownloadUrl -OutFile $TempFile

  if ($FileExtension -eq "zip")
  {
    Expand-Archive -Path $TempFile -DestinationPath $InstallPath -Force
    # --- strip-components=1 equivalent for zip archives ---
    $items = Get-ChildItem -LiteralPath $InstallPath
    $dirs  = $items | Where-Object { $_.PSIsContainer }
    $hasBin = Test-Path -LiteralPath (Join-Path $InstallPath "bin")

    if (-not $hasBin -and $dirs.Count -eq 1)
    {
      $root = $dirs[0].FullName
      Write-Host "Fixing zip layout: moving '$root' contents to '$InstallPath'"
      Get-ChildItem -LiteralPath $root -Force | ForEach-Object {
        Move-Item -LiteralPath $_.FullName -Destination $InstallPath -Force
      }
      Remove-Item -LiteralPath $root -Force -Recurse
    }
  }
  else
  {
    # Requires tar (available by default on modern Windows).
    tar -xzf $TempFile -C $InstallPath --strip-components=1
  }

  Remove-Item $TempFile -Force

  $guCmd = Join-Path $InstallPath "bin\gu.cmd"
  $guExe = Join-Path $InstallPath "bin\gu.exe"

  if (Test-Path $guCmd) {
    & $guCmd install native-image
  } elseif (Test-Path $guExe) {
    & $guExe install native-image
  } else {
    Write-Host "gu not found in $InstallPath\bin - assuming native-image is bundled (GraalVM 23+), skipping"
  }
}

function Install-VSBuildTools
{
  param (
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$InstallPath,
    # Only the x64 MSVC toolset and the Windows SDK (cl, link, lib, rc), without the VCTools workload and its
    # recommended components; keeps the Windows Docker image small.
    [switch]$Minimal
  )

  $ErrorActionPreference = 'Stop'

  if ([string]::IsNullOrWhiteSpace($Version) -or [string]::IsNullOrWhiteSpace($InstallPath))
  {
    Write-Host "Usage: Install-VSBuildTools -Version <version> -InstallPath <install_path> [-Minimal]"
    return 1
  }

  $Components = @(
    "--add", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
    "--add", "Microsoft.VisualStudio.Component.Windows11SDK.22621"
  )
  if (-not $Minimal)
  {
    $Components = @("--includeRecommended", "--add", "Microsoft.VisualStudio.Workload.VCTools") + $Components
  }

  $BaseUrl = "https://aka.ms/vs"
  $InstallerName = "vs_buildtools.exe"
  $DownloadUrl = "$BaseUrl/$Version/release/$InstallerName"
  $InstallerPath = Join-Path -Path $PWD -ChildPath $InstallerName

  try
  {
    Write-Host "Downloading Visual Studio Build Tools from: $DownloadUrl"
    Invoke-DownloadWithProgress -Uri $DownloadUrl -OutFile $InstallerPath

    Write-Host "Starting installer..."
    $Process = Start-Process -FilePath $InstallerPath `
            -ArgumentList (@(
      "--quiet",
      "--wait",
      "--norestart",
      "--nocache",
      "--installPath", "`"$InstallPath`""
    ) + $Components) `
            -Wait -NoNewWindow -PassThru

    # 3010: success, a reboot is required
    if ($Process.ExitCode -ne 0 -and $Process.ExitCode -ne 3010)
    {
      throw "Visual Studio Build Tools installer failed with exit code $( $Process.ExitCode )"
    }

    Write-Host "Installation completed successfully."
  }
  finally
  {
    if (Test-Path $InstallerPath)
    {
      Remove-Item $InstallerPath -Force
      Write-Host "Cleaned up installer: $InstallerName"
    }
  }
}

function Install-CMake
{
  param (
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$Sha256,
    [Parameter(Mandatory = $true)][string]$InstallPath
  )

  $ErrorActionPreference = 'Stop'
  $DownloadUrl = "https://github.com/Kitware/CMake/releases/download/v$Version/cmake-$Version-windows-x86_64.zip"
  # Strip the trailing separator, otherwise the temporary path below ends up inside the install path.
  $InstallPath = $InstallPath.TrimEnd('\', '/')
  # The archive is checked and extracted next to the install path and renamed into place at the end, so an
  # interrupted install leaves no half-filled directory behind.
  $TempPath = "$InstallPath.tmp.$PID"

  try
  {
    New-Item -ItemType Directory -Force -Path $TempPath | Out-Null
    $Archive = Join-Path $TempPath "cmake.zip"
    Write-Host "Downloading CMake from $DownloadUrl"
    Invoke-DownloadWithProgress -Uri $DownloadUrl -OutFile $Archive

    $ActualSha256 = (Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash
    if ($ActualSha256 -ne $Sha256)
    {
      throw "SHA-256 mismatch for $DownloadUrl`: expected $Sha256, got $ActualSha256"
    }

    # The tar of Windows (bsdtar) reads zip and strips the root directory. Called by its full path: a GNU tar from Git
    # earlier on PATH reads neither zip nor paths with a drive letter.
    & "$env:SystemRoot\System32\tar.exe" -xf $Archive -C $TempPath --strip-components=1
    if ($LASTEXITCODE -ne 0) { throw "tar failed to extract $Archive (exit code $LASTEXITCODE)" }
    Remove-Item -LiteralPath $Archive -Force

    # Another build on this machine may have completed the install meanwhile and may be running from it: keep it.
    if (Test-Path -LiteralPath (Join-Path $InstallPath "bin\cmake.exe"))
    {
      Write-Host "CMake already installed at $InstallPath by another build"
      return
    }
    if (Test-Path -LiteralPath $InstallPath) { Remove-Item -LiteralPath $InstallPath -Recurse -Force }
    Move-Item -LiteralPath $TempPath -Destination $InstallPath
  }
  finally
  {
    if (Test-Path -LiteralPath $TempPath) { Remove-Item -LiteralPath $TempPath -Recurse -Force }
  }
}