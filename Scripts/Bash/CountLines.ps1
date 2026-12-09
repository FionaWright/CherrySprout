
$extensions = @(".cpp", ".h", ".hlsl", ".hlsli")
$total = 0

foreach ($ext in $extensions) {
    $count = Get-ChildItem -Path . -Recurse -File -Filter "*$ext" |
        ForEach-Object {
            (Get-Content -LiteralPath $_.FullName | Measure-Object -Line).Lines
        } |
        Measure-Object -Sum |
        Select-Object -ExpandProperty Sum

    if ($null -eq $count) { $count = 0 }

    Write-Host ("{0,-12} {1,8} lines" -f $ext, $count)
    $total += $count
}

$cmakeCount = Get-ChildItem -Path . -Recurse -File -Filter "CMakeLists.txt" |
    ForEach-Object {
        (Get-Content -LiteralPath $_.FullName | Measure-Object -Line).Lines
    } |
    Measure-Object -Sum |
    Select-Object -ExpandProperty Sum

if ($null -eq $cmakeCount) { $cmakeCount = 0 }

Write-Host ("{0,-12} {1,8} lines" -f "CMakeLists", $cmakeCount)

$total += $cmakeCount

Write-Host "--------------------------------"
Write-Host ("{0,-12} {1,8} lines" -f "TOTAL", $total)
