// Task Manager's default Memory column for these active applications is
// approximately the private working set, not Private Bytes or total Working Set.
const { session, delay } = require('./session.cjs');
const fs = require('node:fs/promises');
const path = require('node:path');
const { execFile } = require('node:child_process');
const { promisify } = require('node:util');
const exec = promisify(execFile);
const median = values => [...values].sort((a, b) => a - b)[Math.floor(values.length / 2)];
(async () => {
  const measurements = [];
  for (const kind of ['Qt', 'Flutter']) {
    const app = await session(kind, { label: 'task-manager' });
    try {
      for (const stage of ['floating', 'details-settings', 'after-hiding']) {
        if (stage === 'details-settings') {
          await app.request('show', { surface: 'settings' });
          await app.request('show', { surface: 'detail' });
        } else if (stage === 'after-hiding') {
          await app.request('show', { surface: 'about' });
          await app.request('show', { surface: 'snap-preview' });
          await delay(800);
          for (const surface of ['snap-preview', 'about', 'settings', 'detail'])
            await app.request('hide', { surface });
        }
        await delay(5000);
        const command = `$ErrorActionPreference='Stop';$rows=@();for($i=0;$i -lt 5;$i++){$m=Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter 'IDProcess=${app.child.pid}';if(-not $m){throw 'Process counter missing'};$rows+=[ordered]@{time=[DateTime]::UtcNow.ToString('o');privateWorkingSetBytes=[long]$m.WorkingSetPrivate;workingSetBytes=[long]$m.WorkingSet;privateBytes=[long]$m.PrivateBytes};Start-Sleep -Milliseconds 400};ConvertTo-Json -InputObject $rows -Compress`;
        const { stdout } = await exec('powershell.exe', ['-NoProfile', '-Command', command], { windowsHide: true });
        const samples = JSON.parse(stdout);
        const result = { kind, stage, pid: app.child.pid, privateWorkingSetMiB: median(samples.map(s => s.privateWorkingSetBytes)) / 1048576, samples };
        measurements.push(result);
        console.log(`${kind} ${stage}: private working set ${result.privateWorkingSetMiB.toFixed(1)} MiB`);
      }
    } finally { await app.stop(); }
  }
  const output = path.resolve(__dirname, '../docs/measurements/2026-10-29/task-manager.json');
  await fs.writeFile(output, JSON.stringify({ date: new Date().toISOString(), rounds: 1, samplesPerStage: 5, counter: 'Win32_PerfRawData_PerfProc_Process.WorkingSetPrivate', configuration: 'Two demo accounts, same defaults as main benchmark; autoRefresh=false, fadeInactive=false, no network.', measurements }, null, 2));
  console.log(output);
})().catch(error => { console.error(error); process.exitCode = 1; });
