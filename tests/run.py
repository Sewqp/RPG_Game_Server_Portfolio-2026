"""Run the local test builds with a disposable loopback MySQL and Redis.
Usage: python tests/run.py [path-to-baseline-exe] from the directory containing check.exe.
"""
import subprocess as sp, tempfile, socket, os, time, secrets, sys, pathlib, shutil
from pathlib import Path
mysql=Path(os.environ['ProgramFiles'])/'MySQL/MySQL Server 8.0'
redis=Path(os.environ['ProgramFiles'])/'Redis'
vcp=Path.home()/'Desktop/vcpkg/installed/x64-windows/bin'
def wait_open(p,n):
    for _ in range(240):
        if p.poll() is not None:raise RuntimeError('Temporary service exited '+str(p.returncode))
        try:
            with socket.create_connection(('127.0.0.1',n),.2):return
        except OSError:time.sleep(.1)
    raise TimeoutError()
def port():
    for _ in range(100):
        with socket.socket() as s:
            try:
                s.bind(('127.0.0.1', 49152 + secrets.randbelow(16384)))
                return s.getsockname()[1]
            except OSError:
                continue
    raise RuntimeError('No temporary loopback port available')
def end(p,cmd,env):
    if p is None or p.poll() is not None:return
    try:sp.run(cmd,env=env,capture_output=True,timeout=8);p.wait(10)
    except sp.TimeoutExpired:p.terminate();p.wait()
def start(args,folder,log):
    return sp.Popen(args,cwd=folder,creationflags=sp.CREATE_NO_WINDOW,stdout=log,stderr=sp.STDOUT)
def run():
    exe=Path('check.exe').resolve(strict=True)
    stages=[('after',exe)]
    owner=len(sys.argv)>1 and sys.argv[1] in ('--owner','--timer')
    if owner:
        ownerExe=Path('owner.exe').resolve(strict=True)
        ownerJS=Path(__file__).resolve().with_name('owner.cjs')
        stages=[('owner',ownerExe)]
    elif len(sys.argv)>1:stages.insert(0,('before',Path(sys.argv[1]).resolve(strict=True)))
    with tempfile.TemporaryDirectory(prefix='rpg_retry_') as d:
        folder=Path(d);pw=secrets.token_hex(22)
        env={**os.environ,'QA_TEST_PW':pw,'PATH':str(mysql/'lib')+';'+str(vcp)+';'+os.environ['PATH']}
        mp=port()
        base=[mysql/'bin/mysqld.exe','--no-defaults','--console','--basedir='+str(mysql),'--datadir='+str(folder/'data'),'--mysqlx=OFF','--innodb-buffer-pool-size=32M','--skip-log-bin']
        p=q=None
        with (folder/'service.log').open('wb') as log:
            try:
                sp.run(base+['--initialize-insecure'],cwd=folder,stdout=log,stderr=sp.STDOUT,check=True,timeout=70,creationflags=sp.CREATE_NO_WINDOW)
                init=folder/'init.sql'
                init.write_text("ALTER USER 'root'@'localhost' IDENTIFIED BY '"+pw+"';\n")
                p=start(base+['--bind-address=127.0.0.1','--port='+str(mp),'--init-file='+init.as_posix()],folder,log)
                wait_open(p,mp)
                # The TCP listener can be live before --init-file and account setup finish.
                for _ in range(80):
                    probe=sp.run([mysql/'bin/mysql.exe','--no-defaults','-h127.0.0.1','-P'+str(mp),
                                  '-uroot','--connect-timeout=2','-Nse','SELECT 1'],
                                 env={**env,'MYSQL_PWD':pw},capture_output=True,timeout=5,
                                 creationflags=sp.CREATE_NO_WINDOW)
                    if probe.returncode==0 and probe.stdout.strip()==b'1':break
                    time.sleep(.1)
                else:raise RuntimeError('Temporary MySQL did not complete login')
                init.unlink()
                print('MySQL and Redis temporary loopback, no production data',flush=True)
                for stage,app in stages:
                    print(stage,flush=True)
                    rp=port()
                    q=start([redis/'redis-server.exe','--bind','127.0.0.1','--port',str(rp),'--dir',str(folder),'--appendonly','no','--save',''],folder,log)
                    wait_open(q,rp)
                    if owner:
                        env['QA_WAIT_TIMER']='yes' if sys.argv[1]=='--timer' else 'no'
                        sp.run(['node',ownerJS,str(mp),str(rp),app],env=env,cwd=folder,timeout=110,check=True)
                    else:
                        sp.run([app,str(mp),str(rp),stage],env=env,cwd=folder,timeout=30,check=True)
                    end(q,[redis/'redis-cli.exe','-p',str(rp),'shutdown','nosave'],env)
            except Exception:
                log.flush()
                print((folder/'service.log').read_text(errors='ignore').replace(pw,'***')[-1250:])
                raise
            finally:
                if q:end(q,[redis/'redis-cli.exe','-p',str(rp),'shutdown','nosave'],env)
                end(p,[mysql/'bin/mysqladmin.exe','--no-defaults','-h127.0.0.1','-P'+str(mp),'-uroot','shutdown'],{**env,'MYSQL_PWD':pw})
if __name__=='__main__':run()
