param([Parameter(Mandatory=$true)][int]$ProcessId,[int]$Samples=12,[int]$IntervalMilliseconds=500)
$ErrorActionPreference='Stop'
$rows=@()
for($i=0;$i -lt $Samples;$i++) {
 $p=Get-Process -Id $ProcessId
 $p.Refresh()
 $rows+= [ordered]@{time=[DateTime]::UtcNow.ToString('o');pid=$ProcessId;workingSetBytes=$p.WorkingSet64;privateBytes=$p.PrivateMemorySize64;cpuSeconds=$p.TotalProcessorTime.TotalSeconds;threads=$p.Threads.Count}
 if($i -lt $Samples-1){Start-Sleep -Milliseconds $IntervalMilliseconds}
}
$children=@(Get-CimInstance Win32_Process -Filter "ParentProcessId=$ProcessId" | Select-Object -ExpandProperty ProcessId)
[ordered]@{samples=$rows;children=$children} | ConvertTo-Json -Depth 5 -Compress
