$ErrorActionPreference = 'Stop'

$gcc = (Get-Command gcc -ErrorAction Stop).Source
$common = @('-std=c11', '-Wall', '-Wextra', '-Werror', '-O2')

& $gcc @common '-Icode' '-o' 'test_core.exe' 'tests/test_core.c' 'code/store.c' 'code/core.c' '-lbcrypt' '-ladvapi32'
if ($LASTEXITCODE -ne 0) { throw 'Core test compilation failed.' }

& '.\test_core.exe'
if ($LASTEXITCODE -ne 0) { throw 'Core tests failed.' }

& $gcc @common '-Icode' '-o' 'test_integration.exe' 'tests/test_integration.c' 'code/store.c' 'code/core.c' '-lbcrypt' '-ladvapi32'
if ($LASTEXITCODE -ne 0) { throw 'Integration test compilation failed.' }

& '.\test_integration.exe'
if ($LASTEXITCODE -ne 0) { throw 'Integration tests failed.' }

& $gcc @common '-mwindows' '-o' 'yican.exe' 'code/store.c' 'code/core.c' 'code/ui.c' '-lbcrypt' '-ladvapi32' '-lgdi32' '-luser32'
if ($LASTEXITCODE -ne 0) { throw 'Desktop compilation failed.' }

Write-Host 'Build and tests passed. Run .\yican.exe to start the desktop app.'
