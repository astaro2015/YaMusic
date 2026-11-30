# Local-only process profiling. No admin, no network, no token or command-line collection.
param([int]$Seconds=120,[int]$Interval=2,[int]$ProcessId=0,[string]$Log="")
$ErrorActionPreference='Stop'
if($Seconds -lt 2 -or $Seconds -gt 3600 -or $Interval -lt 1 -or $Interval -gt $Seconds){throw 'Invalid duration or interval'}
if($ProcessId -eq 0){
 $candidates=@(Get-Process -Name YaMusic -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 })
 if($candidates.Count -ne 1){throw 'Start YaMusic or pass -ProcessId for the actual runtime process (not the launcher).'}
 $ProcessId=$candidates[0].Id
}
$p=Get-Process -Id $ProcessId
if($p.ProcessName -notin @('YaMusic','YaMusicNativeAudio')){throw 'Not a YaMusic runtime or native helper process'}
$started=$p.StartTime
if(!$Log){$dir=Split-Path -Parent $p.Path;if((Split-Path -Leaf $dir) -eq 'bin' -and (Split-Path -Leaf (Split-Path -Parent $dir)) -eq 'runtime'){$dir=Split-Path -Parent (Split-Path -Parent $dir)};$Log=Join-Path $dir ('YaMusic-resources-'+$p.ProcessName+'-'+$ProcessId+'-'+(Get-Date -Format 'yyyyMMdd-HHmmss')+'.csv')}
if(Test-Path -LiteralPath $Log){throw 'Log already exists'}
$clock=[Diagnostics.Stopwatch]::StartNew();$lastT=0.0;$lastCpu=$p.TotalProcessorTime.TotalSeconds
$rows=0
while($clock.Elapsed.TotalSeconds -lt $Seconds){
 Start-Sleep -Seconds $Interval
 try{$p=Get-Process -Id $ProcessId -ErrorAction Stop;if($p.StartTime -ne $started){break};$now=$clock.Elapsed.TotalSeconds;$cpu=$p.TotalProcessorTime.TotalSeconds;$dt=$now-$lastT;if($dt -le 0){continue};$core=100*($cpu-$lastCpu)/$dt
 [pscustomobject]@{seconds=[math]::Round($now,3);cpu_one_core_pct=[math]::Round($core,2);cpu_total_pct=[math]::Round($core/[Environment]::ProcessorCount,2);working_set_mib=[math]::Round($p.WorkingSet64/1MB,2);private_mib=[math]::Round($p.PrivateMemorySize64/1MB,2);handles=$p.HandleCount;threads=$p.Threads.Count} | Export-Csv -LiteralPath $Log -NoTypeInformation -Append -Encoding UTF8
 $rows++;$lastT=$now;$lastCpu=$cpu}catch{Write-Warning $_;break}
}
if($rows -eq 0){throw 'No samples recorded'}
Write-Host "Saved $rows samples: $Log"
