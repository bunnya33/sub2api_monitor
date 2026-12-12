param([int]$ProcessId,[int]$Count=7,[int]$IntervalMilliseconds=300)
$ErrorActionPreference='Stop'
$rows=@()
for($sample=0;$sample -lt $Count;$sample++){
 $counter=Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "IDProcess=$ProcessId"
 if(-not $counter){throw 'Process counter missing'}
 $process=Get-Process -Id $ProcessId -ErrorAction Stop
 $rows += [ordered]@{
  time=[DateTime]::UtcNow.ToString('o')
  privateWorkingSetBytes=[long]$counter.WorkingSetPrivate
  workingSetBytes=[long]$counter.WorkingSet
  privateBytes=[long]$counter.PrivateBytes
  handles=$process.HandleCount
  threads=$process.Threads.Count
  cpuSeconds=$process.TotalProcessorTime.TotalSeconds
 }
 if($sample -lt $Count-1){Start-Sleep -Milliseconds $IntervalMilliseconds}
}
ConvertTo-Json -InputObject $rows -Compress
