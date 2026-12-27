# run.ps1 -Kind ladder|engine : run finished binaries on this Windows with a cleaned environment.
param([string]$Kind)
$ErrorActionPreference = 'Stop'
$bin = (Resolve-Path bin).Path; $res = Join-Path $PWD 'results'; New-Item -Force -ItemType Directory $res | Out-Null
$rows = New-Object System.Collections.ArrayList; $modules = @{}
$tool = '(?i)^(vcruntime|msvcp\d|msvcr\d|concrt|vcomp|libgcc|libstdc|libwinpthread|msys-|cyg)'
Set-ItemProperty 'HKCU:\Software\Microsoft\Windows\Windows Error Reporting' DontShowUI 1 -ErrorAction SilentlyContinue

function Run($name, $exe, $argv = '', $expect = @(0), $dir = $null, $timeout = 60, $envs = @{}, $want = $null, [switch]$quiet, [switch]$copy) {
  if (-not $dir) { $dir = Join-Path $res $name }
  [IO.Directory]::CreateDirectory($dir) | Out-Null
  $log = Join-Path $res "$name.txt"; $mod = Join-Path $res "$name.modules"
  $p = New-Object System.Diagnostics.Process; $s = $p.StartInfo
  $s.FileName = $(if ([IO.Path]::IsPathRooted($exe)) { $exe } else { Join-Path $bin $exe }); $s.Arguments = $argv; $s.WorkingDirectory = $dir; $s.UseShellExecute = $false
  $s.RedirectStandardOutput = $true; $s.RedirectStandardError = $true; $s.StandardOutputEncoding = [Text.Encoding]::UTF8; $s.StandardErrorEncoding = [Text.Encoding]::UTF8
  $keep = @{}; foreach ($k in 'SystemRoot','SystemDrive','windir','TEMP','TMP','USERNAME','USERPROFILE','COMPUTERNAME','APPDATA','LOCALAPPDATA','ProgramData','PROCESSOR_ARCHITECTURE','NUMBER_OF_PROCESSORS') { $keep[$k] = [Environment]::GetEnvironmentVariable($k) }
  $s.Environment.Clear(); foreach ($k in $keep.Keys) { if ($keep[$k]) { $s.Environment[$k] = $keep[$k] } }
  $s.Environment['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"; $s.Environment['XW_MODLOG'] = $mod; foreach ($k in $envs.Keys) { $s.Environment[$k] = $envs[$k] }
  $w = [Diagnostics.Stopwatch]::StartNew(); [void]$p.Start(); $o = $p.StandardOutput.ReadToEndAsync(); $e = $p.StandardError.ReadToEndAsync()
  if ($p.WaitForExit($timeout * 1000)) { $code = $p.ExitCode } else { $p.Kill(); $code = 'TIMEOUT' }
  $p.WaitForExit(); $text = $o.Result + $e.Result; [IO.File]::WriteAllText($log, $text + "`nexit=$code`n")
  $foreign = @(); if (Test-Path -LiteralPath $mod) { foreach ($m in [IO.File]::ReadAllLines($mod)) { $leaf = Split-Path -Leaf $m; $modules[$m.ToLower()] = 1
    if ($leaf -match $tool -or -not ($m.StartsWith($env:SystemRoot, 'OrdinalIgnoreCase') -or $m.StartsWith($bin, 'OrdinalIgnoreCase') -or $m.StartsWith($res, 'OrdinalIgnoreCase') -or $m.StartsWith($script:driver, 'OrdinalIgnoreCase'))) { $foreign += $m } } }
  $ok = ($expect -contains $code) -and (-not $want -or $text -match $want) -and -not $foreign
  $hex = $(if ($code -is [int] -and $code -lt 0) { '0x{0:X8}' -f $code } else { "$code" })
  $r = [pscustomobject]@{ Result = $(if ($ok) { 'PASS' } else { 'FAIL' }); Name = $name; Exit = $hex; Sec = [math]::Round($w.Elapsed.TotalSeconds, 1); Foreign = ($foreign -join ' '); Text = $text }
  if (-not $quiet) { [void]$rows.Add($r); Write-Host ("{0} {1,-46} exit={2,-10} {3}s {4}" -f $r.Result, $name, $hex, $r.Sec, $r.Foreign); if (-not $ok) { ($text -split "`n" | Select-Object -Last 14) | ForEach-Object { Write-Host "     | $_" } } }
  return $r
}
function Show($r, $pattern) { $r.Text -split "`n" | Where-Object { $_ -match $pattern } | ForEach-Object { Write-Host "     . $($_.Trim())" } }
function Note($t) { Write-Host "NOTE $t" }
$script:driver = Join-Path $PWD 'driver'
$cv = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
Write-Host "WINDOWS $((Get-CimInstance Win32_OperatingSystem).Caption) build $($cv.CurrentBuild).$($cv.UBR) arch=$((Get-CimInstance Win32_OperatingSystem).OSArchitecture) image=$env:ImageOS $env:ImageVersion"
Write-Host "ucrtbase $((Get-Item $env:SystemRoot\System32\ucrtbase.dll).VersionInfo.FileVersion); LongPathsEnabled=$((Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem').LongPathsEnabled); GPU: $((Get-CimInstance Win32_VideoController).Name -join ', '); sound: $((Get-CimInstance Win32_SoundDevice).Name -join ', ')"
$uni = [string]::Concat([char]0x0416, [char]0x0443, [char]0x043a, ' ', [char]0x00e9, ' ', [char]0x65e5)

# shader tests were compiled with the build machine's path; give them the repository's own shaders there
$root = (Split-Path -Qualifier $res) + '\home\runner'; New-Item -Force -ItemType Directory "$root\w" | Out-Null; if (-not (Test-Path "$root\w\xray")) { New-Item -ItemType Junction -Path "$root\w\xray" -Target $env:GITHUB_WORKSPACE | Out-Null }
if ($env:XW_BUILD_ROOT) { $t = (Split-Path -Qualifier $res) + $env:XW_BUILD_ROOT.Replace('/', '\'); if (-not (Test-Path $t)) { New-Item -Force -ItemType Directory (Split-Path $t) | Out-Null; New-Item -ItemType Junction -Path $t -Target $env:GITHUB_WORKSPACE | Out-Null } }

if ($Kind -eq 'ladder') {
  $r = Run '1_c' '1.exe' 'hello' -want 'tls=42 setjmp=5'; Show $r '^(argc|tls)'
  $r = Run '2_cxx' '2.exe' -want 'fails=0'; Show $r 'FAIL|cout works|threw'; Write-Host "     . $(([regex]::Matches($r.Text, '(?m)^ok ')).Count) checks ok"
  $r = Run '4_dxc' '4.exe'; Show $r 'create|compile|SPIR|bad'
  $r = Run '5_lua' '5.exe' -want 'us each'; Show $r '^(version|20000|ffi|nested|\[)'
  foreach ($c in 9, 10) { $r = Run "5_lua_case$c" '5.exe' "$c" -want 'C\+\+ exception'; Show $r 'dtors' }
  $r = Run '3_sdl_no_vulkan_driver' '3.exe' '' @(0, 2, 3) -want 'SDL 3'; Show $r '.'
  foreach ($m in 'flush', 'noflush') { $lost = 0; for ($i = 0; $i -lt 40; ++$i) { $q = Run "3_exit_$m" '3.exe' '' @(0, 2, 3) -quiet -envs $(if ($m -eq 'noflush') { @{ XW_NOFLUSH = '1' } } else { @{} }); if ($q.Text -notmatch 'SDL 3') { ++$lost } }
    if ($m -eq 'flush') { [void]$rows.Add([pscustomobject]@{ Result = $(if ($lost) { 'FAIL' } else { 'PASS' }); Name = '3_output_kept_at_exit_x40'; Exit = "$lost lost"; Sec = 0; Foreign = ''; Text = '' }) }
    Note "SDL program, $m at exit: output lost in $lost of 40 runs" }
  Run '9_exports_used' '9.exe' "`"$bin\imports-ladder.txt`"" | ForEach-Object { Show $_ 'MISSING|checked' }
  Run '9_exports_whole_def' '9.exe' "`"$bin\def-names.txt`"" | ForEach-Object { Show $_ 'MISSING|checked' }
  $r = Run '8_paths_plain' '8.exe'; Show $r '.'
  $r = Run '8_paths_utf8_manifest' '8m.exe' 'strict'; Show $r '.'
  $d = Join-Path $res $uni; [IO.Directory]::CreateDirectory($d) | Out-Null
  $r = Run '8_paths_utf8_manifest_unicode_cwd' '8m.exe' 'strict' -dir $d; Show $r 'ACP|FAIL|failures'
  foreach ($c in @(@('av', @(-1073741819), 'handler signal=11.*addr=0000000000000010'), @('stack', @(-1073741571), 'handler signal=11'), @('stackthread', @(-1073741571), 'handler signal=11'), @('throw', @(3, -1073740791), 'terminating.*boom'), @('throwthread', @(3, -1073740791), 'terminating.*boom'), @('noexcept', @(3, -1073740791), 'terminating'), @('rethrow', @(3, -1073740791), 'terminating.*boom'), @('abort', @(3, -1073740791), 'handler signal=22'), @('handler', @(7), 'set_terminate ran'))) {
    $r = Run "10_crash_$($c[0])" '10.exe' $c[0] $c[1] -want $c[2]; Show $r 'handler|terminat' }
  # LuaJIT 2.0 needs 512 MB of contiguous memory below 2 GB; the layout changes with every start
  $n = 300; $bad = 0; $heaps = @{}; $w = [Diagnostics.Stopwatch]::StartNew()
  for ($i = 0; $i -lt $n; ++$i) { $q = Run '5_lua_low2gb' '5.exe' '99' -quiet; if ($q.Result -ne 'PASS' -or $q.Text -notmatch 'low=1 rc=0') { ++$bad; Write-Host "     | start $i exit=$($q.Exit) $($q.Text.Trim())" }; if ($q.Text -match 'heap=(\w+)') { $heaps[$Matches[1]] = 1 + $heaps[$Matches[1]] } }
  [void]$rows.Add([pscustomobject]@{ Result = $(if ($bad) { 'FAIL' } else { 'PASS' }); Name = "5_lua_low2gb_x$n"; Exit = "$bad bad"; Sec = [math]::Round($w.Elapsed.TotalSeconds, 1); Foreign = ''; Text = '' })
  Write-Host "$($rows[-1].Result) LuaJIT pool below 2 GB: $($n - $bad)/$n starts, $($heaps.Count) distinct addresses: $(($heaps.Keys | Sort-Object | Select-Object -First 12) -join ' ')"
} elseif ($Kind -eq 'engine') {
  $r = Run '6_xrcore' '6.exe' -want 'failures=0'; Show $r 'FAIL|failures|user='
  foreach ($c in @(@('crash', @(-1073741819)), @('stack', @(-1073741571)), @('throw', @(3, -1073740791)))) {
    $r = Run "6_xrcore_$($c[0])" '6.exe' $c[0] $c[1]; Get-ChildItem -Recurse "$res\6_xrcore_$($c[0])" -Filter *.log | ForEach-Object { Get-Content $_.FullName | Where-Object { $_ -match 'fatal' } | ForEach-Object { Write-Host "     . log: $_" } }; Show $r 'terminat|uncaught' }
  $d = Join-Path $res $uni; [IO.Directory]::CreateDirectory($d) | Out-Null
  $r = Run '6_xrcore_unicode_dir_plain' '6.exe' '' @(0, 1, 3, -1073740791) -dir $d; Show $r 'FAIL|failures|path='
  $d2 = Join-Path $res ($uni + '2'); [IO.Directory]::CreateDirectory($d2) | Out-Null; foreach ($f in '6m.exe') { [IO.File]::Copy("$bin\$f", (Join-Path $d2 $f), $true) }
  $r = Run '6_xrcore_unicode_dir_utf8_manifest' (Join-Path $d2 '6m.exe') -dir $d2 -want 'failures=0'; Show $r 'FAIL|failures|path='
  $r = Run '7_openal_dummy' '7.exe' -envs @{ SDL_AUDIO_DRIVER = 'dummy' }; Show $r '.'
  $r = Run '7_openal_real_device' '7.exe' '' @(0, 1); Show $r '.'
  if (Test-Path "$bin\9.exe") { Run '9_exports_used' '9.exe' "`"$bin\imports-engine.txt`"" | ForEach-Object { Show $_ 'MISSING|checked' } }
  foreach ($t in Get-Content "$bin\tests.txt") { $x = @(0); if ($t -match 'vulkan_device') { $x = @(0, 77) }; if ($t -match 'tracer') { $x = @(0, 1) }; $r = Run $t "$t.exe" '' $x -timeout 180; if ($t -match 'device|tracer') { Show $r 'SKIP|FATAL|error|FAIL' } }
  function Game($dir) { [IO.Directory]::CreateDirectory("$dir\gamedata\configs") | Out-Null; [IO.File]::WriteAllText("$dir\fsgame.ltx", (@('$app_data_root$ = true| false| $fs_root$| appdata\', '$game_data$ = true| true| $fs_root$| gamedata\', '$game_config$ = true| false| $game_data$| configs\', '$game_scripts$ = true| false| $game_data$| scripts\', '$game_shaders$ = true| true| $game_data$| shaders\', '$logs$ = true| false| $app_data_root$| logs\', '$screenshots$ = true| false| $app_data_root$| screenshots\', '$game_saves$ = true| false| $app_data_root$| savedgames\', '$arch_dir$ = false| false| $fs_root$') -join "`r`n") + "`r`n") }
  function Engine($name, $exe, $dir, [switch]$quiet) { Get-ChildItem -LiteralPath $dir -Recurse -Filter *.log -ErrorAction SilentlyContinue | Remove-Item -Force; $r = Run $name $exe '' @(1) -dir $dir -quiet:$true; $l = ''; Get-ChildItem -LiteralPath $dir -Recurse -Filter *.log -ErrorAction SilentlyContinue | ForEach-Object { $l += [IO.File]::ReadAllText($_.FullName) }; if ($l -notmatch 'File System Ready' -or $l -notmatch 'Cannot find file.*system\.ltx') { $r.Result = 'FAIL' }; $r.Text = $l + $r.Text; if (-not $quiet) { [void]$rows.Add($r); Write-Host ("{0} {1,-46} exit={2,-10} {3}s {4}" -f $r.Result, $name, $r.Exit, $r.Sec, $r.Foreign); Show $r 'CPU:|FS:|Ready|Cannot find|fatal' }; return $r }
  $g = "$res\game"; Game $g; [void](Engine 'AnomalyR5_start' 'AnomalyR5.exe' $g)
  $bad = 0; $n = 40; for ($i = 0; $i -lt $n; ++$i) { $q = Engine 'AnomalyR5_repeat' 'AnomalyR5.exe' $g -quiet; if ($q.Result -ne 'PASS') { ++$bad; Write-Host "     | start $i exit=$($q.Exit)" } }
  [void]$rows.Add([pscustomobject]@{ Result = $(if ($bad) { 'FAIL' } else { 'PASS' }); Name = "AnomalyR5_start_x$n"; Exit = "$bad bad"; Sec = 0; Foreign = ''; Text = '' }); Write-Host "$($rows[-1].Result) AnomalyR5 repeated start: $($n - $bad)/$n"
  $g = Join-Path $res ("game " + $uni); Game $g; $r = Engine 'AnomalyR5_unicode_dir_utf8_manifest' 'AnomalyR5m.exe' $g
}

# Software Vulkan, run time only: a loader already on the image (Windows or Edge) and Mesa lavapipe
$sys = Get-Item "$env:SystemRoot\System32\vulkan-1.dll" -ErrorAction SilentlyContinue
if ($sys -or $env:PROCESSOR_ARCHITECTURE -eq 'AMD64') {
  $edge = if ($sys) { $sys } else { Get-ChildItem 'C:\Program Files (x86)\Microsoft\Edge\Application','C:\Program Files\Google\Chrome\Application' -Recurse -Filter vulkan-1.dll -ErrorAction SilentlyContinue | Select-Object -First 1 }
  if (-not $edge) { Note 'no Vulkan loader on this image' } else {
    New-Item -Force -ItemType Directory $driver | Out-Null; $z = "$driver\mesa.7z"; Invoke-WebRequest -UseBasicParsing 'https://github.com/pal1000/mesa-dist-win/releases/download/26.3.3/mesa3d-26.3.3-release-msvc.7z' -OutFile $z
    if ((Get-FileHash $z).Hash -ne '13e1eac06eae95235d9fc539479e76249aae620073db2a9f3724c25a4d92f48c') { throw 'mesa hash' }
    & 'C:\Program Files\7-Zip\7z.exe' x $z "-o$driver" x64\vulkan_lvp.dll x64\lvp_icd.x86_64.json x64\*.dll -y | Out-Null
    $icd = (Get-ChildItem "$driver\x64\lvp_icd*.json")[0].FullName; New-Item -Force 'HKLM:\SOFTWARE\Khronos\Vulkan\Drivers' | Out-Null; New-ItemProperty -Force 'HKLM:\SOFTWARE\Khronos\Vulkan\Drivers' -Name $icd -PropertyType DWord -Value 0 | Out-Null
    if (-not $sys) { Copy-Item $edge.FullName $bin }; Note "Vulkan loader $($edge.VersionInfo.FileVersion) from $($edge.DirectoryName); driver lavapipe 26.3.3"
    if ($Kind -eq 'ladder') { $r = Run 'VK_3_sdl_vulkan' '3.exe'; Show $r '.' }
    else { foreach ($t in Get-Content "$bin\devtests.txt") { $r = Run "VK_$t" 'dev.exe' $t -timeout 240 -envs @{ XW_NO_VALIDATION = '1' } -want "RUN $t"; Show $r 'SKIP|FAIL:'
        if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64' -and $r.Result -ne 'PASS') { $q = Run "SSE_$t" 'dev.exe' $t -quiet -timeout 240 -envs @{ XW_NO_VALIDATION = '1'; LP_NATIVE_VECTOR_WIDTH = '128'; GALLIUM_OVERRIDE_CPU_CAPS = 'sse4.1' } -want "RUN $t"; Note "$t with lavapipe limited to 128-bit SSE: $($q.Result) exit=$($q.Exit)" }
        Get-ChildItem "$res\VK_$t" -Filter *.log -ErrorAction SilentlyContinue | ForEach-Object { Get-Content $_.FullName | Where-Object { $_ -match 'Selected GPU|FAIL|error' } | Select-Object -Last 4 | ForEach-Object { Write-Host "     . $_" } } } }
  }
} else { Note 'no Vulkan loader on this image' }

$sysm = @($modules.Keys | Where-Object { $_.StartsWith($env:SystemRoot.ToLower()) } | ForEach-Object { Split-Path -Leaf $_ } | Sort-Object -Unique)
Write-Host "MODULES from Windows ($($sysm.Count)): $($sysm -join ' ')"
Write-Host "Outside System32: $(($modules.Keys | Where-Object { -not $_.StartsWith($bin.ToLower()) -and -not $_.StartsWith($res.ToLower()) -and -not $_.StartsWith($env:SystemRoot.ToLower()) }) -join ' ')"
Write-Host "`nSUMMARY pass=$(@($rows | Where-Object Result -eq PASS).Count) fail=$(@($rows | Where-Object Result -eq FAIL).Count)"; $rows | Select-Object Result, Name, Exit, Sec | Export-Csv -NoTypeInformation "$res\summary.csv"
$rows | Where-Object Result -eq FAIL | ForEach-Object { Write-Host "  FAIL $($_.Name) exit=$($_.Exit) $($_.Foreign)" }
if (@($rows | Where-Object Result -eq FAIL).Count) { exit 1 }
