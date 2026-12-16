param(
    [string]$Target = "",
    [switch]$TestsOnly,
    [string]$JuceDir = "",
    [string]$AsioSdkDir = "",
    [string]$ClapDir = "",
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"

if ($JuceDir -eq "" -and $env:OPENJX8P_JUCE_DIR) {
    $JuceDir = $env:OPENJX8P_JUCE_DIR
}

$buildPlugin = if ($TestsOnly) { "OFF" } else { "ON" }

$cmakeArgs = @(
    "-B", "build",
    "-DCMAKE_BUILD_TYPE=$Config",
    "-DOPENJX8P_BUILD_PLUGIN=$buildPlugin"
)
if ($JuceDir -ne "" -and (Test-Path $JuceDir) -and (-not $TestsOnly)) {
    $cmakeArgs += "-DOPENJX8P_JUCE_DIR=$JuceDir"
}
if ($AsioSdkDir -ne "") {
    $cmakeArgs += "-DOPENAM_ASIO_SDK_DIR=$AsioSdkDir"
}
if ($ClapDir -ne "") {
    $cmakeArgs += "-DOPENAM_CLAP_DIR=$ClapDir"
}

& cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($Target -ne "") {
    & cmake --build build --config $Config --target $Target --parallel
} else {
    & cmake --build build --config $Config --parallel
}
exit $LASTEXITCODE
