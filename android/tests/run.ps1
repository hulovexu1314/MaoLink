#requires -Version 7.2
# From MaoLink, after the desktop Qt and Android dependencies are installed:
#   ./android/tests/run.ps1 -JsonJar <path-to-JVM-compatible-android-json.jar>
# Uses the desktop JVM, host doubles and a test-only JNI adapter. No Android device.
param(
    [Parameter(Mandatory)][string] $JsonJar,
    [string] $Cache = "$PSScriptRoot/../../../work/maolink-build",
    [string] $Qt = "$PSScriptRoot/../../build-native/sdk",
    [string] $Build = "$PSScriptRoot/../../build-native/android-tests"
)
$ErrorActionPreference = 'Stop'
$oldJava = $env:JAVA_HOME
$oldPath = $env:Path
try {
    $json = (Resolve-Path -LiteralPath $JsonJar).Path
    $android = (Resolve-Path -LiteralPath "$Cache/sdk/platforms/android-36/android.jar").Path
    $qtRoot = (Resolve-Path -LiteralPath $Qt).Path
    $env:JAVA_HOME = (Resolve-Path -LiteralPath "$Cache/jdk/jdk-17.0.21.1+2").Path
    $env:Path = "$qtRoot/bin;$oldPath"
    cmake.exe -S $PSScriptRoot -B $Build -A x64 "-DCMAKE_PREFIX_PATH=$qtRoot"
    if ($LASTEXITCODE) { throw "Host JNI configuration failed" }
    cmake.exe --build $Build --config Release
    if ($LASTEXITCODE) { throw "Host JNI build failed" }

    $src = "$PSScriptRoot/../app/src/main/java/io/maolink/app"
    $stubs = "$Build/stubs"
    New-Item -ItemType Directory -Path $stubs -Force | Out-Null
    $javac = "$env:JAVA_HOME/bin/javac.exe"
    $options = @('-J-Dfile.encoding=UTF-8','-encoding','UTF-8')
    $lambda = "$Cache/sdk/build-tools/36.0.0/core-lambda-stubs.jar"
    Set-Content "$stubs/R.java" 'package io.maolink.app; final class R { static final class drawable {static final int ic_shieldcheck=1;} }'
    $files = (Get-ChildItem -LiteralPath $src -Filter '*.java').FullName
    & $javac @options -source 8 -target 8 -bootclasspath "$android;$lambda" -d "$Build/classes" $files "$stubs/R.java"
    if ($LASTEXITCODE) { throw "App compilation failed" }

    # Swap only the AndroidKeyStore constructor in a disposable source copy.
    # Keep the real read, save, loadCatalog and prune paths for file tests.
    $cp = "$Build/classes;$json;$android"
    $vault = Get-Content -Raw -LiteralPath "$src/Vault.java"
    $start = $vault.IndexOf('    Vault(Context')
    $end = $vault.IndexOf('    private AtomicFile file(')
    if ($start -lt 0 -or $end -le $start) { throw "Update the Vault constructor fixture" }
    $ctor = '    Vault(File dir) throws Exception { root=dir; key=KeyGenerator.getInstance("AES").generateKey(); }'
    Set-Content "$stubs/Vault.java" ($vault.Substring(0,$start) + $ctor + [Environment]::NewLine + $vault.Substring($end))
    & $javac @options -cp $cp -d "$Build/storage" "$stubs/Vault.java" "$PSScriptRoot/AtomicFile.java" `
        "$PSScriptRoot/SystemClock.java" "$PSScriptRoot/Regression.java" "$PSScriptRoot/HealthExtra.java" `
        "$PSScriptRoot/RoutingExtra.java" "$PSScriptRoot/SubscriptionExtra.java"
    if ($LASTEXITCODE) { throw "Catalog, traffic and selection test compilation failed" }
    & "$env:JAVA_HOME/bin/java.exe" -ea "-Djava.library.path=$Build/Release" `
        -cp "$Build/storage;$cp" io.maolink.app.Regression
    if ($LASTEXITCODE) { throw "Catalog, traffic or selection regression failed" }

    # Isolated test-only HTTPS service with a transient certificate. No system trust changes.
    & $javac @options -cp $cp -d "$Build/storage" "$PSScriptRoot/HttpsRegression.java"
    if ($LASTEXITCODE) { throw "HTTPS test compilation failed" }
    & "$env:JAVA_HOME/bin/java.exe" -ea -cp "$Build/storage;$cp" io.maolink.app.HttpsRegression
    if ($LASTEXITCODE) { throw "Loopback HTTPS regression failed" }

    # The real App.class runs its single-threaded worker. UI posts run inline.
    $platform = @{
        Context='package android.content; public class Context {}'
        Application='package android.app; public class Application extends android.content.Context {public void onCreate() {}}'
        Looper='package android.os; public class Looper { public static Looper getMainLooper(){return null;} }'
        Handler='package android.os; public class Handler { public Handler(Looper ignored){} public boolean post(Runnable r){r.run(); return true;} }'
        Toast='package android.widget; public class Toast {public static Toast makeText(android.content.Context app, CharSequence msg, int duration){return new Toast();} public void show(){}}'
    }
    $sources = foreach ($name in $platform.Keys) {
        Set-Content "$stubs/$name.java" $platform[$name]
        "$stubs/$name.java"
    }
    & $javac @options -cp $cp -d "$Build/mode" $sources "$PSScriptRoot/SystemClock.java" "$PSScriptRoot/ModeRegression.java"
    if ($LASTEXITCODE) { throw "Mode and selection test compilation failed" }
    & "$env:JAVA_HOME/bin/java.exe" -ea "-Djava.library.path=$Build/Release" -cp "$Build/mode;$cp" io.maolink.app.ModeRegression
    if ($LASTEXITCODE) { throw "Mode or selection regression failed" }

    # Separate classpath for the engine double. Reuse the encrypted storage fixture.
    & $javac @options -cp "$Build/storage;$cp" -d "$Build/subscriptions" $sources "$PSScriptRoot/SubscriptionWorker.java"
    if ($LASTEXITCODE) { throw "Subscription worker compilation failed" }
    & "$env:JAVA_HOME/bin/java.exe" -ea "-Djava.library.path=$Build/Release" `
        -cp "$Build/subscriptions;$Build/storage;$cp" io.maolink.app.SubscriptionWorker
    if ($LASTEXITCODE) { throw "Subscription worker regression failed" }
} finally {
    $env:JAVA_HOME = $oldJava
    $env:Path = $oldPath
}
