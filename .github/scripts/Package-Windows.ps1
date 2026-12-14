[CmdletBinding()]
param(
    [ValidateSet('x64')]
    [string] $Target = 'x64',
    [ValidateSet('Debug', 'RelWithDebInfo', 'Release', 'MinSizeRel')]
    [string] $Configuration = 'RelWithDebInfo'
)

$ErrorActionPreference = 'Stop'

if ( $DebugPreference -eq 'Continue' ) {
    $VerbosePreference = 'Continue'
    $InformationPreference = 'Continue'
}

if ( $env:CI -eq $null ) {
    throw "Package-Windows.ps1 requires CI environment"
}

if ( ! ( [System.Environment]::Is64BitOperatingSystem ) ) {
    throw "Packaging script requires a 64-bit system to build and run."
}

if ( $PSVersionTable.PSVersion -lt '7.2.0' ) {
    Write-Warning 'The packaging script requires PowerShell Core 7. Install or upgrade your PowerShell version: https://aka.ms/pscore6'
    exit 2
}

function Package {
    trap {
        Write-Error $_
        exit 2
    }

    $ProjectRoot = Resolve-Path -Path "$PSScriptRoot/../.."
    $BuildSpecFile = "${ProjectRoot}/buildspec.json"

    $UtilityFunctions = Get-ChildItem -Path $PSScriptRoot/utils.pwsh/*.ps1 -Recurse
    foreach( $Utility in $UtilityFunctions ) {
        Write-Debug "Loading $($Utility.FullName)"
        . $Utility.FullName
    }

    $BuildSpec = Get-Content -Path ${BuildSpecFile} -Raw | ConvertFrom-Json
    $ProductName = $BuildSpec.name
    $ProductVersion = $BuildSpec.version

    $OutputName = "${ProductName}-${ProductVersion}-windows-${Target}"
    $ReleaseDir = "${ProjectRoot}/release"
    $PluginStageDir = "${ReleaseDir}/${Configuration}/${ProductName}"

    if ( -not (Test-Path -Path $PluginStageDir -PathType Container) ) {
        throw "Staged plugin directory not found: ${PluginStageDir}"
    }

    Remove-Item -ErrorAction 'SilentlyContinue' -Path @(
        "${ReleaseDir}/${ProductName}-*-windows-*.zip",
        "${ReleaseDir}/${ProductName}-*-windows-*.msi",
        "${ReleaseDir}/windows.zip",
        "${ReleaseDir}/windows-installer.zip"
    )

    Log-Group "Archiving windows.zip (${ProductName})..."
    Compress-Archive -Force -Path $PluginStageDir -CompressionLevel Optimal -DestinationPath "${ReleaseDir}/${OutputName}.zip"
    Copy-Item -Force -Path "${ReleaseDir}/${OutputName}.zip" -Destination "${ReleaseDir}/windows.zip"
    Log-Group

    Log-Group "Building Windows MSI Installer (windows-installer.zip)..."
    $WixProj = "${ProjectRoot}/installer/DepthFX.wixproj"
    $MsiOutDir = "${ReleaseDir}/msi_out"
    if ( Test-Path $MsiOutDir ) {
        Remove-Item -Path $MsiOutDir -Recurse -Force
    }

    Invoke-External dotnet build $WixProj -c Release "-p:AppVersion=${ProductVersion}" "-p:PluginDir=${PluginStageDir}" -o $MsiOutDir

    $BuiltMsi = Get-ChildItem -Path $MsiOutDir -Filter "*.msi" | Select-Object -First 1
    if ( -not $BuiltMsi ) {
        throw "Expected .msi installer was not generated in ${MsiOutDir}"
    }

    $FinalMsi = "${ReleaseDir}/${OutputName}.msi"
    Copy-Item -Force -Path $BuiltMsi.FullName -Destination $FinalMsi
    Compress-Archive -Force -Path $FinalMsi -CompressionLevel Optimal -DestinationPath "${ReleaseDir}/windows-installer.zip"
    Log-Group
}

Package
