"""Real store uninstall/catalog/reinstall, including interrupted deletion."""
from pathlib import Path
import json
import subprocess
import tempfile
from prepare_device_package import encode_metadata

HERE = Path(__file__).resolve().parents[1]
STORE = HERE.parents[1] / 'projects/mosaico_shell/components/app_store'
with tempfile.TemporaryDirectory() as temporary:
    base = Path(temporary)
    source = base / 'uninstall.c'
    source.write_text('#define unlink test_unlink\n' + (STORE/'app_store_uninstall.c').read_text())
    harness = base / 'harness.c'
    harness.write_text('''#include "app_store.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int test_unlink(const char *p) {
    if (getenv("FAIL_DELETE") && strstr(p,"/versions/1/app.elf")) {errno=EIO;return -1;}
    return unlink(p);
}
int main(int argc,char **v) {
    assert(argc==7);app_store_record_t *r=calloc(1,sizeof(*r));assert(r);
    int result=-999;unsigned count=0;
    if (!strcmp(v[1],"install")) result=app_store_install(v[2],v[3],1,v[4]);
    if (!strcmp(v[1],"activate")) result=app_store_activate(v[2],v[3],1);
    if (!strcmp(v[1],"query")) result=app_store_read_active(v[2],v[3],r);
    if (!strcmp(v[1],"remove")) result=app_store_uninstall(v[2],v[3],atoi(v[4])!=0);
    if (!strcmp(v[1],"catalog")) {
        result=app_store_catalog(v[2],v[3],atoi(v[4])!=0,r,&count);
        printf("%u %s\\n",count,r->app_id);
    }
    if(result!=atoi(v[5]))fprintf(stderr,"actual=%d expected=%s\\n",result,v[5]);assert(result==atoi(v[5]));free(r);return 0;
}
''')
    binary = base / 'test'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
        '-Wno-deprecated-declarations', '-fsanitize=address,undefined',
        '-I', str(STORE/'include'), '-I', str(STORE/'private'),
        str(STORE/'app_store.c'), str(STORE/'app_store_transaction.c'),
        str(STORE/'app_store_catalog.c'), str(source), str(harness),
        str(HERE/'tests/store_hash_macos.c'), '-o', str(binary)], check=True)
    template = json.loads((HERE/'out/mirror/1/manifest.json').read_text())
    elf = (HERE/'out/mirror/1/app.elf').read_bytes()
    root = base/'apps';root.mkdir()
    packages = {}
    for app in ('mirror', 'another'):
        folder = base/app;folder.mkdir();packages[app] = folder
        (folder/'app.elf').write_bytes(elf)
        (folder/'manifest.bin').write_bytes(encode_metadata(dict(template,app_id=app),elf))

    def run(command, app='mirror', value='', expected=0, fault=False):
        import os
        env = dict(os.environ)
        if fault: env['FAIL_DELETE'] = '1'
        return subprocess.run([str(binary), command, str(root), app,
            str(value), str(expected), 'reserved'], check=True, env=env,
            stdout=subprocess.PIPE, text=True).stdout.strip()

    for app in packages:
        run('install',app,packages[app]);run('activate',app)
        data = root/app/'data';data.mkdir();(data/'settings').write_text(app)
    sentinel = root/'container-state';sentinel.write_text('preserve')
    assert run('catalog', 'mirror', 0)=='2 mirror'
    assert run('catalog', 'mirror', 1)=='2 another'
    assert run('catalog', 'another', 1)=='2 mirror'
    run('remove',value=0,expected=-2,fault=True)
    assert (root/'mirror/.uninstall').is_file()
    run('query',expected=1)
    run('install',value=packages['mirror'],expected=-3)
    run('activate',expected=-3)  # The existing uninstall marker blocks activation.
    run('query',expected=1)  # A blocked activation leaves the package hidden.
    run('remove',value=1,expected=-1)  # Cannot change persisted data policy.
    run('remove',value=0)  # New process explicitly resumes the interrupted delete.
    assert not (root/'mirror/versions').exists()
    assert (root/'mirror/data/settings').read_text()=='mirror'
    assert run('catalog', 'mirror', 0)=='1 another'
    run('install',value=packages['mirror']);run('activate');run('query')
    assert (root/'mirror/data/settings').read_text()=='mirror'
    # A link cannot make removal traverse into another app's data.
    (root/'mirror/versions/link').symlink_to(root/'another/data',target_is_directory=True)
    run('remove',value=1)
    assert not (root/'mirror/data').exists()
    assert (root/'another/data/settings').read_text()=='another'
    run('remove',app='../another',value=1,expected=-1)
    assert sentinel.read_text()=='preserve'
    run('query',app='another')
    (root/'alias').symlink_to(root/'another',target_is_directory=True)
    run('remove',app='alias',value=1,expected=-1)
    run('query',app='another')
    run('remove',app='another',value=1)
    assert run('catalog','mirror',0,expected=1)=='0'
print('App management: catalog, interrupted deletion, data policies, isolation and same-version reinstall passed')
