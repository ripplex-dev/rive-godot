"""Start only the standalone sample and take snapshots in the two post-close windows."""
from pathlib import Path
import subprocess
import sys

device, output = sys.argv[1:]
out = Path(output)
out.mkdir(parents=True, exist_ok=True)
adb = ['adb', '-s', device]
app = 'dev.riveatlas.sample'
subprocess.run(adb + ['shell', 'am', 'start', '-S', '-W', '-n', app + '/.Atlas'], check=True)
pid = subprocess.check_output(adb + ['shell', 'pidof', app], text=True).strip()
(out / 'pid').write_text(pid + '\n')
with (out / 'console.log').open('w') as log, subprocess.Popen(
        adb + ['logcat', '-T', '10000', '--pid=' + pid], stdout=subprocess.PIPE, text=True, errors='replace') as proc:
    try:
        for line in proc.stdout:
            log.write(line)
            log.flush()
            if 'ATLAS mem ' in line:
                n = line.split()[-2]
                (out / f'{n}.mem').write_bytes(subprocess.check_output(adb + ['shell', 'dumpsys', 'meminfo', app]))
            if 'ATLAS PASS interactive' in line:
                break
            if any(key in line for key in ('ATLAS FAIL', 'SCRIPT ERROR:', 'Fatal signal', 'FATAL EXCEPTION')):
                raise SystemExit(line)
        else:
            raise SystemExit('lost log stream')
    finally:
        proc.terminate()
subprocess.run(['bash', 'scripts/check.sh', 'android', device, output], check=True)
