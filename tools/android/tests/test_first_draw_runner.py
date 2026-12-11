"""Exercise private first-draw transfer/report handling with a fake ADB only."""
from contextlib import redirect_stdout
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

RUNNER=Path(__file__).resolve().parents[1]/'test_ctr.py'
spec=importlib.util.spec_from_file_location('ctr_runner_under_test',RUNNER)
runner=importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class FirstDrawRunner(unittest.TestCase):
    def run_case(self, *, corrupt=False, draw_count=1, exit_code=0):
        with TemporaryDirectory() as directory:
            root=Path(directory)
            (root/'config').mkdir()
            base={'commit':'synthetic-test-pin'}
            (root/'config/android-base.json').write_text(json.dumps(base))
            files={}
            for name,stage in {
                'mm3d_first_draw_probe':'first-draw','code.bin':'startup','process-manifest.json':'startup',
                'libtriaevum_title_aot.so':'title','libc++_shared.so':'title','romfs.bin':'extracted',
            }.items():
                relative='extracted/mm3d-eur-rev1' if stage=='extracted' else 'local/android-'+stage+'-stage'
                target=root/relative/name
                target.parent.mkdir(parents=True,exist_ok=True)
                payload=('synthetic fixture for '+name).encode()
                target.write_bytes(payload)
                files[name]={'stage':stage,'bytes':len(payload),'sha256':hashlib.sha256(payload).hexdigest()}
            scope='real_title_first_pica_draw_offscreen_not_game_boot'
            manifest={'base':base,'scope':scope,'private_game_derived':True,
                      'source_manifest_sha256':'synthetic-fixture','files':files}
            (root/'local/android-first-draw-stage/manifest.json').write_text(json.dumps(manifest))
            remote={}
            image=b'P6\n2 1\n255\n'+bytes([0,255,0,0,0,255])
            captured=[]

            def fake_adb(arguments, **kwargs):
                self.assertEqual(arguments[:2],['adb','-d'])
                command=arguments[2:]
                captured.append(command)
                output=''
                status=0
                if command==['get-state']:
                    output='device\n'
                elif command[:1]==['push']:
                    remote[command[2]]=Path(command[1]).read_bytes()
                elif command[:1]==['pull']:
                    payload=remote[command[1]]
                    Path(command[2]).write_bytes(payload[:-1] if corrupt else payload)
                elif command[:2]==['shell','sha256sum']:
                    output=hashlib.sha256(remote[command[2]]).hexdigest()+'  '+command[2]+'\n'
                elif command[:3]==['shell','getprop','ro.product.model']:
                    output='FAKE ADB UNIT TEST - not a phone\n'
                elif command[:1]==['shell'] and command[1].startswith('timeout 60 '):
                    directories={key.rsplit('/',1)[0] for key in remote}
                    self.assertEqual(len(directories),1)
                    remote[next(iter(directories))+'/first-draw.ppm']=image
                    output=json.dumps({'scope':scope,'pass':exit_code==0,'boundary':'first_draw',
                        'graphics':{'draws':draw_count,'image_written':True,'image':{'width':2,'height':1}}})
                    status=exit_code
                else:
                    self.assertIn(command[:2],(['shell','mkdir'],['shell','chmod']))
                return subprocess.CompletedProcess(arguments,status,stdout=output,stderr='')

            with patch.object(runner,'ROOT',root), patch.object(runner.subprocess,'run',side_effect=fake_adb), \
                    patch.object(sys,'argv',[str(RUNNER),'--first-draw']), redirect_stdout(io.StringIO()):
                status=runner.main()
            reports=list((root/'local/android-logs').glob('first-draw-*.json'))
            self.assertEqual(len(reports),1)
            report=json.loads(reports[0].read_text())
            self.assertEqual(report['model'],'FAKE ADB UNIT TEST - not a phone')
            self.assertFalse(report['presented_in_window'])
            self.assertTrue(report['remote_hashes_verified'])
            self.assertEqual(len([item for item in captured if item[0]=='push']),6)
            self.assertEqual(report['requested_svc_limit'],4096)
            self.assertEqual(len([item for item in captured if item[0]=='pull']),1)
            return status,report

    def test_complete_capture(self):
        status,report=self.run_case()
        self.assertEqual(status,0)
        self.assertTrue(report['capture_verified'])
        self.assertTrue(report['pass'])
        self.assertTrue(report['image']['private_game_derived'])

    def test_truncated_capture_fails(self):
        status,report=self.run_case(corrupt=True)
        self.assertEqual(status,1)
        self.assertFalse(report['pass'])
        self.assertFalse(report['capture_verified'])
        self.assertIn('incomplete',report['capture_error'])

    def test_more_than_one_draw_cannot_pass(self):
        status,report=self.run_case(draw_count=2)
        self.assertEqual(status,1)
        self.assertTrue(report['capture_verified'])
        self.assertFalse(report['pass'])

    def test_faulted_partial_draw_retains_image_but_fails(self):
        status,report=self.run_case(exit_code=1)
        self.assertEqual(status,1)
        self.assertTrue(report['capture_verified'])
        self.assertFalse(report['pass'])


if __name__=='__main__':
    unittest.main()
