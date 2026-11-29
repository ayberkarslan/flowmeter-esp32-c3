import importlib.util
import io
import json
from pathlib import Path
import tempfile
import unittest

spec=importlib.util.spec_from_file_location('usb_ui',Path(__file__).resolve().parents[1]/'scripts/usb_ui.py')
usb=importlib.util.module_from_spec(spec);spec.loader.exec_module(usb)

class BackupsTest(unittest.TestCase):
    def test_durable_rows_and_reconnect(self):
        with tempfile.TemporaryDirectory() as directory:
            store=usb.Backups(directory)
            row=dict(file_id=1,file_name='../su.txt',sample=1,epoch_ms=1795900000123,elapsed_ms=100,pulses=36,hz=360,flow_l_min=60,volume_l=.1)
            store.sample('device',row);row['sample']=3;store.sample('device',row);store.close()
            live=next(Path(directory).rglob('*.live.txt'));text=live.read_text()
            self.assertIn('missing live samples 2..2',text);self.assertIn('.123Z',text)
            store=usb.Backups(directory);store.sample('device',row);store.close()
            self.assertEqual(live.read_text().count('3,2026'),1)
    def test_complete_copies_never_overwrite(self):
        with tempfile.TemporaryDirectory() as directory:
            store=usb.Backups(directory)
            first=store.complete('device','same.txt',io.BytesIO(b'first'),True)
            second=store.complete('device','same.txt',io.BytesIO(b'second'),True)
            self.assertNotEqual(first,second);self.assertEqual(first.read_bytes(),b'first');self.assertEqual(second.read_bytes(),b'second')
    def test_websocket_frame_sizes(self):
        self.assertEqual(usb.ws_frame('x')[:2],b'\x81\x01')
        self.assertEqual(usb.ws_frame('x'*200)[:4],b'\x81\x7e\x00\xc8')
        self.assertEqual(usb.ws_frame('x'*70000)[1],127)

class CatalogTest(unittest.TestCase):
    def test_prefers_complete_and_preserves_live_only_records(self):
        with tempfile.TemporaryDirectory() as directory:
            folder=Path(directory)/'device';folder.mkdir()
            for name in ['run.live.txt','run.snapshot-a.txt','run.complete-b.txt','run.complete-c.txt','active.live.txt','ignored.part','raw.bin']:
                (folder/name).write_text('data')
            catalog=usb.RecordCatalog(directory)
            rows=catalog.list()
            self.assertEqual(len(rows),2)
            completed=next(r for r in rows if r['name']=='run')
            self.assertEqual(completed['kind'],'complete')
            self.assertEqual(completed['file_name'],'run.complete-c.txt')
            self.assertEqual(catalog.path(completed['key']).read_text(),'data')
            self.assertEqual(next(r for r in rows if r['name']=='active')['kind'],'live')
    def test_rejects_traversal_and_external_symlink(self):
        with tempfile.TemporaryDirectory() as directory, tempfile.TemporaryDirectory() as outside:
            target=Path(outside)/'private.txt';target.write_text('private')
            catalog=usb.RecordCatalog(directory)
            with self.assertRaises(usb.BridgeError):catalog.path(str(target))
            with self.assertRaises(usb.BridgeError):catalog.path('../private.txt')
            (Path(directory)/'link.txt').symlink_to(target)
            self.assertEqual(catalog.list(),[])
    def test_missing_directory_is_empty(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(usb.RecordCatalog(Path(directory)/'missing').list(),[])


class ProtocolTest(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.bridge=usb.Bridge(None,self.tmp.name);self.bridge.connected=True
    def tearDown(self):
        self.bridge.fail_pending('test complete');self.bridge.backups.close();self.tmp.cleanup()
    def test_chunked_text_download(self):
        p=self.bridge.enqueue('download',{})
        self.bridge.dispatch(dict(type='download_begin',id=p.id,name='su.txt',encoding='text'))
        self.bridge.dispatch(dict(type='download_chunk',id=p.id,chunk='örnek\n'))
        self.bridge.dispatch(dict(type='download_end',id=p.id,error=''))
        self.assertTrue(p.done.is_set());self.assertEqual(p.file.read(),'örnek\n'.encode());p.file.close()
    def test_chunked_binary_backup(self):
        p=self.bridge.enqueue('download',{})
        self.bridge.dispatch(dict(type='download_begin',id=p.id,name='raw.bin',encoding='hex'))
        self.bridge.dispatch(dict(type='download_chunk',id=p.id,chunk='00ff80'))
        self.bridge.dispatch(dict(type='download_end',id=p.id,error=''))
        self.assertEqual(p.file.read(),b'\x00\xff\x80');p.file.close()
    def test_disconnect_fails_pending_without_deleting_data(self):
        p=self.bridge.enqueue('stop',{})
        self.bridge.fail_pending('disconnected')
        self.assertTrue(p.done.is_set());self.assertEqual(p.code,503)
    def test_reply_updates_shared_state(self):
        p=self.bridge.enqueue('hello',{})
        state=dict(type='telemetry',boot_id='a',device_id='x',sequence=1,has_record=False)
        self.bridge.dispatch(dict(type='reply',id=p.id,code=200,data=state))
        self.assertEqual(self.bridge.state()['transport'],'usb');self.assertEqual(self.bridge.device,'x')

if __name__=='__main__':unittest.main()
