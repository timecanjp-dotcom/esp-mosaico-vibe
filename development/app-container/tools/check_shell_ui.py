"""Drive native GSP pointer input through its documented control API.
Official mosaico.py builds/starts/stops the backend and simulator. No device I/O.
"""
from pathlib import Path
import errno, json, os, socket, subprocess, sys, tempfile, time
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[3]
TOOLS=Path(__file__).resolve().parent
PROJECT=ROOT/'projects/mosaico_shell'
sys.path.insert(0,str(PROJECT/'managed_components/espressif__esp-gsp/tools/sim_bridge'))
from rpc_client import Peer

def check_case(case, output):
    folder=output/case;folder.mkdir()
    state_file=folder/'state.json'
    with tempfile.TemporaryDirectory(prefix='mosaico-ui-',dir='/tmp') as short:
        api_socket=Path(short)/'control.sock'
        transport=os.environ.get('MOSAICO_SIM_API_TRANSPORT','unix')
        if transport=='tcp':
            # Documented loopback API transport; no device/Gateway access.
            with socket.socket(socket.AF_INET,socket.SOCK_STREAM) as reservation:
                reservation.bind(('127.0.0.1',0));api_address=reservation.getsockname()
            api_url=f'tcp://{api_address[0]}:{api_address[1]}'
        elif transport=='unix':
            api_address=str(api_socket);api_url='unix://'+str(api_socket)
        else:raise ValueError('Unsupported simulator API transport')
        env=dict(os.environ,MOSAICO_REAL_SIM=os.environ['GSP_SIM_EXECUTABLE'],
                 GSP_SIM_EXECUTABLE=str(TOOLS/'sim_host_with_api.py'),
                 MOSAICO_SIM_API=api_url,
                 MOSAICO_SIM_API_JSON=str(PROJECT/'build-sim/shell_backend_assets/bundle_gsp.api.json'),
                 MOSAICO_SIM_STATE_FILE=str(state_file),MOSAICO_SIM_CASE=case)
        with (folder/'run.log').open('w') as log:
            process=subprocess.Popen([sys.executable,str(ROOT/'mosaico.py'),'project','sim',
                '--project',str(PROJECT),'--headless','--duration','10'],cwd=ROOT,
                env=env,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
            sock=socket.socket(socket.AF_INET if transport=='tcp' else socket.AF_UNIX,socket.SOCK_STREAM)
            reader=writer=None
            try:
                deadline=time.monotonic()+90
                while True:
                    if process.poll() is not None:raise RuntimeError(f'{case}: preview stopped; see {folder}/run.log')
                    try:sock.connect(api_address);break
                    except OSError as error:
                        if error.errno==errno.EISCONN:break
                        if error.errno not in (errno.ENOENT,errno.ECONNREFUSED):raise
                        if time.monotonic()>=deadline:raise TimeoutError('Simulator control socket not ready')
                        sock.close()
                        sock=socket.socket(socket.AF_INET if transport=='tcp' else socket.AF_UNIX,socket.SOCK_STREAM)
                        time.sleep(.1)
                reader=sock.makefile('rb');writer=sock.makefile('wb');peer=Peer(reader,writer)
                def call(method,params=None):
                    reply=peer.call(method,params)
                    if 'error' in reply:raise RuntimeError(reply)
                    return reply.get('result')
                def state(page,error=0,**expected):
                    end=time.monotonic()+4
                    while time.monotonic()<end:
                        try:value=json.loads(state_file.read_text())
                        except (FileNotFoundError,json.JSONDecodeError):value={}
                        if value.get('page')==page and value.get('error')==error and all(value.get(k)==v for k,v in expected.items()):
                            call('wait',{'frames':8});return value
                        if process.poll() is not None:raise RuntimeError('Preview stopped while waiting for state')
                        time.sleep(.05)
                    raise AssertionError(f'{case}: expected page={page} error={error}, got {value}')
                def capture(name):
                    call('screenshot',{'path':str(folder/(name+'.png')),'format':'png'})
                    if not (folder/(name+'.png')).is_file():raise AssertionError('Screenshot not saved')
                    if name in ('start-error','stop-error') or (case=='video' and name=='waiting'):
                        # Check a real rendered error surface, not merely the
                        # business error flag. PPM needs no extra image package.
                        ppm=folder/(name+'.ppm')
                        call('screenshot',{'path':str(ppm),'format':'ppm'})
                        magic,dimensions,maximum,pixels=ppm.read_bytes().split(b'\n',3)
                        assert magic==b'P6' and dimensions==b'480 480' and maximum==b'255'
                        def pixel(x,y):return pixels[(y*480+x)*3:(y*480+x+1)*3]
                        if case=='video' and name=='waiting':
                            center=pixel(240,240)
                            assert center[1]>180 and center[0]<50 and center[2]<50, 'Canvas frame is not visible'
                            return
                        background=pixel(10,10)
                        assert all(sum(pixel(x,y))+15<sum(background) for x,y in [(40,400),(435,420)]), 'Error surface is absent in rendered frame'
                def tap(x,y):call('tap',{'x':x,'y':y})
                def swipe_bottom():
                    call('feed_pointer',{'x':240,'y':470,'pressed':True});call('wait',{'frames':2})
                    call('feed_pointer',{'x':240,'y':410,'pressed':True});call('wait',{'frames':2})
                    call('feed_pointer',{'x':240,'y':350,'pressed':False})
                initial=state(0);capture('home')
                if case=='catalog':
                    assert initial['app_count']==2
                    tap(224,180);state(2,app_name='mirror');capture('second-app')
                    tap(70,30);state(0)
                    tap(80,180);state(2,app_name='light_camera');tap(70,30);state(0)
                    call('feed_pointer',{'x':224,'y':180,'pressed':True});call('wait',{'frames':60})
                    call('feed_pointer',{'x':224,'y':180,'pressed':False});state(7,app_name='mirror')
                    tap(200,210);state(5);tap(110,350)
                    state(0,app_name='light_camera',app_count=1,installed=True);capture('sibling-retained')
                elif case=='management':
                    tap(410,70);state(4);capture('add-app')
                    tap(70,30);state(0)
                    def hold_icon():
                        call('feed_pointer',{'x':80,'y':180,'pressed':True})
                        call('wait',{'frames':60})
                        call('feed_pointer',{'x':80,'y':180,'pressed':False})
                        state(7)
                    hold_icon();capture('manage')
                    tap(200,210);assert not state(5)['erase_data'];capture('delete-confirm')
                    tap(330,350);assert state(0)['installed'], 'Cancel removed app'
                    hold_icon();tap(200,210);state(5)
                    tap(200,265);state(5,erase_data=True)
                    tap(200,265);state(5,erase_data=False)
                    tap(110,350);assert not state(0)['installed'];capture('deleted')
                    tap(410,70);state(4);tap(70,30);state(0)
                elif case=='empty':
                    assert not initial['installed'] and initial['app_count']==0
                    tap(80,180);call('wait',{'frames':30});state(0)
                else:
                    tap(80,180)
                    if case=='start-fail':state(0,1);capture('start-error')
                    else:
                        state(2);capture('waiting')
                        if case=='normal':
                            # Ordinary viewfinder motion cannot request exit.
                            call('drag',{'x1':240,'y1':300,'x2':240,'y2':180})
                            call('wait',{'frames':30})
                            assert json.loads(state_file.read_text())['page']==2
                        swipe_bottom()
                        if case=='stop-fail':state(3,2);capture('stop-error')
                        else:
                            state(0);capture('returned')
                            tap(80,180);state(2)
                            tap(70,30)
                            state(0)
                (folder/'input-result.json').write_text(json.dumps({'case':case,'input_passed':True},indent=2))
                # The official runner closes its own backend/simulator normally.
                code=process.wait(timeout=20)
                if code:raise RuntimeError(f'Official preview exited {code}; see {folder}/run.log')
                print(f'{case}: input and state checks passed; screenshots saved',flush=True)
            finally:
                try:sock.shutdown(socket.SHUT_RDWR)
                except OSError:pass
                if reader is not None:reader.close()
                if writer is not None:writer.close()
                sock.close()
                if process.poll() is None:
                    os.killpg(process.pid,__import__('signal').SIGINT)
                    try:process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        process.terminate();process.wait(timeout=10)

if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--case',choices=['normal','empty','start-fail','stop-fail','video','management','catalog'])
    args=parser.parse_args();args.output.mkdir(parents=True,exist_ok=True)
    cases=[args.case] if args.case else ['normal','empty','start-fail','stop-fail','video','management','catalog']
    for case in cases:check_case(case,args.output)
    (args.output/'result.json').write_text(json.dumps({'native_input_passed':True,
        'cases':cases,
        'visual_review_pending':True,'hardware_tested':False},indent=2))
    print(f'Native UI input checks complete; visual review remains: {args.output}',flush=True)
