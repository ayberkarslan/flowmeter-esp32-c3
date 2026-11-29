#!/usr/bin/env python3
"""Local USB UI and durable PC backup. Uses only Python's stdlib and pyserial."""
from __future__ import annotations
import argparse
import base64
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import queue
import re
import secrets
import shutil
import socket
import struct
import tempfile
import threading
import time
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, quote, urlencode, urlsplit

try:
    import serial
    from serial.tools.list_ports import comports
except ImportError:
    serial = None

ROOT = Path(__file__).resolve().parents[1]
CSV_HEADER = 'sample,timestamp_utc,elapsed_ms,pulses,hz,flow_l_min,volume_l\n'


def safe_name(name):
    value = re.sub(r'[\x00-\x1f/\\:*?"<>|]', '_', str(name)).strip('. ')
    return value[:160] or 'record.txt'


def utc_text(epoch):
    return dt.datetime.fromtimestamp(epoch / 1000, dt.timezone.utc).isoformat(timespec='milliseconds').replace('+00:00', 'Z') if epoch else ''


def ws_frame(payload, opcode=1):
    data = payload.encode() if isinstance(payload, str) else payload
    prefix = bytes([0x80 | opcode])
    if len(data) < 126:
        return prefix + bytes([len(data)]) + data
    if len(data) <= 65535:
        return prefix + b'\x7e' + struct.pack('!H', len(data)) + data
    return prefix + b'\x7f' + struct.pack('!Q', len(data)) + data


class Backups:
    def __init__(self, root):
        self.root = Path(root)
        self.lock = threading.Lock()
        self.files = {}
        self.error = ''
        self.last_complete = ''

    def folder(self, device):
        directory = self.root / safe_name(device or 'unknown')
        directory.mkdir(parents=True, exist_ok=True)
        return directory

    def sample(self, device, row):
        key = (device, int(row['file_id']))
        with self.lock:
            try:
                if key not in self.files:
                    name = Path(safe_name(row['file_name'])).stem + '.live.txt'
                    path = self.folder(device) / name
                    # Never truncate an earlier PC backup. Continue from its last complete CSV row.
                    previous = 0
                    if path.exists():
                        with path.open('rb') as old:
                            old.seek(max(0, path.stat().st_size - 8192))
                            for line in old.read().decode('utf-8', 'replace').splitlines():
                                fields = line.split(',')
                                if len(fields) == 7 and fields[0].isdigit():
                                    previous = max(previous, int(fields[0]))
                    file = path.open('ab', buffering=0)
                    if not path.stat().st_size:
                        file.write(('# USB live backup; authoritative complete copy remains on ESP\n' + CSV_HEADER).encode())
                    else:
                        file.write(b'\n# USB backup reconnected\n')
                    self.files[key] = [file, previous]
                file, previous = self.files[key]
                n = int(row['sample'])
                if n <= previous:
                    return
                if n != previous + 1:
                    file.write(f'# missing live samples {previous + 1}..{n - 1}; complete copy will be reconciled from ESP\n'.encode())
                    self.error = 'PC canlı yedeğinde USB kesintisi var; tam kopya ESP dosyasından alınacak.'
                text = f"{n},{utc_text(row.get('epoch_ms', 0))},{row['elapsed_ms']},{row['pulses']},{row['hz']:.4f},{row['flow_l_min']:.6f},{row['volume_l']:.6f}\n"
                file.write(text.encode())
                os.fsync(file.fileno())
                self.files[key][1] = n
            except (OSError, ValueError, KeyError) as exc:
                self.error = f'PC yedeği yazılamadı: {exc}. ESP kaydını indirin.'

    def complete(self, device, name, source, final):
        folder = self.folder(device)
        marker = 'complete' if final else 'snapshot'
        stamp = dt.datetime.now(dt.timezone.utc).strftime('%Y%m%dT%H%M%S%f')
        original = Path(safe_name(name))
        target = folder / f'{original.stem}.{marker}-{stamp}-{secrets.token_hex(3)}{original.suffix}'
        part = target.with_name(target.name + '.part')
        try:
            source.seek(0)
            with part.open('xb') as out:
                shutil.copyfileobj(source, out)
                out.flush()
                os.fsync(out.fileno())
            # Atomic publication without replacing an existing file. .part remains if publication fails.
            os.link(part, target)
            part.unlink()
            if os.name == 'posix':
                descriptor = os.open(folder, os.O_RDONLY | getattr(os, 'O_DIRECTORY', 0))
                try:
                    os.fsync(descriptor)
                finally:
                    os.close(descriptor)
            self.last_complete = str(target)
            self.error = ''
            return target
        except OSError as exc:
            self.error = f'PC tam yedeği tamamlanamadı: {exc}. ESP dosyası korunuyor.'
            raise

    def close(self):
        with self.lock:
            for file, _ in self.files.values():
                try:
                    os.fsync(file.fileno())
                    file.close()
                except OSError:
                    pass
            self.files.clear()


class RecordCatalog:
    """Browse only the configured backup directory; works without a connected ESP."""
    def __init__(self, root):
        self.root = Path(root).resolve()

    def path(self, key):
        candidate = (self.root / key).resolve()
        try:
            candidate.relative_to(self.root)
        except ValueError:
            raise BridgeError('Geçersiz kayıt yolu.', 400)
        if not candidate.is_file() or candidate.suffix.lower() not in ('.txt', '.csv'):
            raise BridgeError('Kayıt bulunamadı.', 404)
        return candidate

    def list(self):
        grouped = {}
        if not self.root.exists():
            return []
        for candidate in self.root.rglob('*'):
            if candidate.suffix.lower() not in ('.txt', '.csv'):
                continue
            try:
                path = self.path(candidate.relative_to(self.root).as_posix())
                stat = path.stat()
            except (BridgeError, OSError):
                continue
            name = path.name
            match = re.match(r'^(.*)\.(complete|snapshot)-.+\.(txt|csv)$', name, re.I)
            if match:
                label, kind = match.group(1), match.group(2).lower()
            elif name.endswith('.live.txt'):
                label, kind = name[:-9], 'live'
            else:
                label, kind = path.stem, 'file'
            key = path.relative_to(self.root).as_posix()
            group = (str(path.parent), label)
            rank = {'complete': 3, 'file': 3, 'live': 2, 'snapshot': 1}[kind]
            entry = dict(key=key, name=label, file_name=name, bytes=stat.st_size,
                         modified_ns=stat.st_mtime_ns, kind=kind, device=path.parent.name,
                         record_id=path.parent.relative_to(self.root).as_posix() + '/' + label,
                         version=f'{stat.st_mtime_ns}:{stat.st_size}')
            previous = grouped.get(group)
            if previous is None or (rank, stat.st_mtime_ns) > previous[0]:
                grouped[group] = ((rank, stat.st_mtime_ns), entry)
        return sorted((item[1] for item in grouped.values()), key=lambda row: row['modified_ns'], reverse=True)


class BridgeError(Exception):
    def __init__(self, message, code=503):
        super().__init__(message)
        self.code = code


class Pending:
    def __init__(self, identifier, operation):
        self.id, self.operation = identifier, operation
        self.done = threading.Event()
        self.lock = threading.Lock()
        self.data, self.error, self.code = None, '', 200
        self.progress = time.monotonic()
        self.file = tempfile.SpooledTemporaryFile(max_size=1024 * 1024) if operation == 'download' else None
        self.name, self.encoding = '', 'text'
        self.cancelled = False


class Bridge:
    def __init__(self, port, backup_root):
        self.port_option = port
        self.backups = Backups(backup_root)
        self.condition = threading.Condition()
        self.pending_lock = threading.Lock()
        self.pending = {}
        self.outgoing = queue.Queue()
        self.jobs = queue.Queue()
        self.job_keys = set()
        self.download_lock = threading.Lock()
        self.stop = threading.Event()
        self.connected = False
        self.cache, self.seen, self.revision = {}, 0.0, 0
        self.connection = None
        self.device, self.generation = '', 0
        self.error = 'ESP USB bağlantısı bekleniyor.'
        self.serial_error = ''
        self.counter = secrets.randbelow(100000000) + 1
        self.threads = []

    def start(self):
        if serial is None:
            raise RuntimeError('pyserial kurulu değil. PlatformIO Python ortamını veya pip install pyserial kullanın.')
        for target in (self.reader, self.reconcile):
            thread = threading.Thread(target=target, daemon=True)
            thread.start()
            self.threads.append(thread)

    def enqueue(self, operation, params):
        with self.pending_lock:
            self.counter += 1
            item = Pending(self.counter, operation)
            self.pending[item.id] = item
        self.outgoing.put((item, params))
        return item

    def request(self, operation, params=None):
        if not self.connected:
            raise BridgeError(self.error)
        item = self.enqueue(operation, params or {})
        while not item.done.wait(.1):
            if self.stop.is_set() or time.monotonic() - item.progress > (30 if operation == 'download' else 15):
                with self.pending_lock:
                    self.pending.pop(item.id, None)
                with item.lock:
                    item.cancelled = True
                    if item.file:
                        item.file.close()
                raise BridgeError('USB yanıtı gecikti; cihazdaki kaydı kontrol edin.', 504)
        if item.code != 200:
            if item.file:
                item.file.close()
            raise BridgeError(item.error or 'USB işlemi başarısız.', item.code)
        return item

    def download(self, params):
        with self.download_lock:
            return self.request('download', params)

    def state(self):
        with self.condition:
            if not self.connected or time.monotonic() - self.seen > 2:
                raise BridgeError(self.error or 'USB verisi güncel değil.')
            result = dict(self.cache)
        result.update(transport='usb', pc_backup_dir=str(self.backups.root.resolve()), pc_backup_error=self.backups.error)
        return result

    def schedule(self, state):
        if not state.get('has_record') or not state.get('file_id'):
            return
        final = not state.get('recording')
        # Initial reconnect snapshot and a complete canonical copy after each explicit stop.
        key = (self.generation, state['file_id'], final)
        if key not in self.job_keys:
            self.job_keys.add(key)
            self.jobs.put((key, self.device, int(state['file_id']), final))

    def dispatch(self, value):
        kind = value.get('type')
        if kind == 'telemetry':
            with self.condition:
                self.cache, self.seen = value, time.monotonic()
                self.device = str(value.get('device_id', self.device))
                self.revision += 1
                self.condition.notify_all()
            self.schedule(value)
        elif kind == 'sample':
            if self.device:
                self.backups.sample(self.device, value)
        elif kind in ('reply', 'download_begin', 'download_chunk', 'download_end'):
            with self.pending_lock:
                item = self.pending.get(value.get('id'))
            if not item:
                return
            with item.lock:
                if item.cancelled:
                    return
                item.progress = time.monotonic()
                try:
                    if kind == 'reply':
                        item.code = int(value.get('code', 500))
                        item.error = value.get('error', '')
                        item.data = value.get('data')
                        if isinstance(item.data, dict) and item.data.get('type') == 'telemetry':
                            self.dispatch(item.data)
                        if item.operation == 'download' and item.code == 200:
                            return
                    elif kind == 'download_begin':
                        if item.operation != 'download':
                            return
                        item.name = safe_name(value['name'])
                        item.encoding = value.get('encoding', 'text')
                        return
                    elif kind == 'download_chunk':
                        if not item.file or not item.name:
                            raise ValueError('İndirme başlığı eksik.')
                        data = bytes.fromhex(value['chunk']) if item.encoding == 'hex' else value['chunk'].encode()
                        item.file.write(data)
                        return
                    else:
                        item.error = value.get('error', '')
                        if item.error or not item.name:
                            item.code = 500
                            item.error = item.error or 'İndirme tamamlanamadı.'
                        if item.file:
                            item.file.seek(0)
                except (ValueError, KeyError, OSError) as exc:
                    item.code, item.error = 500, str(exc)
                with self.pending_lock:
                    self.pending.pop(item.id, None)
                item.done.set()

    def fail_pending(self, message):
        with self.pending_lock:
            values, self.pending = list(self.pending.values()), {}
        for item in values:
            with item.lock:
                item.code, item.error = 503, message
                item.done.set()

    def select_port(self):
        if self.port_option:
            return self.port_option
        ports = [p for p in comports() if p.vid == 0x303A and p.pid == 0x1001]
        if len(ports) != 1:
            raise BridgeError('ESP USB bağlantısı bekleniyor.' if not ports else 'Birden fazla ESP var; --port ile seçin.')
        return ports[0].device

    def reader(self):
        while not self.stop.is_set():
            try:
                port = self.select_port()
                connection = serial.Serial()
                connection.port, connection.baudrate = port, 115200
                connection.timeout, connection.write_timeout = .05, 2
                # Linux CDC drivers may assert both lines before pyserial applies them.
                # Keep DTR asserted while deasserting RTS, then clear DTR with RTS already idle.
                # Clearing DTR first while RTS is asserted resets the C3.
                connection.dtr, connection.rts = True, False
                if os.name == 'posix':
                    connection.exclusive = True
                connection.open()
                connection.dtr = False
                self.connection, self.connected = connection, True
                self.error, self.seen = '', 0
                self.generation += 1
                self.enqueue('hello', {})
                last_clock, last_data = 0.0, time.monotonic()
                buffer = bytearray()
                while not self.stop.is_set():
                    if time.monotonic() - last_clock > 60:
                        self.enqueue('clock', {'utc_ms': int(time.time() * 1000)})
                        last_clock = time.monotonic()
                    for _ in range(8):
                        try:
                            item, params = self.outgoing.get_nowait()
                        except queue.Empty:
                            break
                        with self.pending_lock:
                            if item.id not in self.pending:
                                continue
                        line = f'@{item.id} {item.operation} {urlencode(params)}\n'.encode()
                        if connection.write(line) != len(line):
                            raise BridgeError('USB komutu tamamlanamadı.')
                    data = connection.read(max(1, min(connection.in_waiting, 8192)))
                    if data:
                        buffer.extend(data)
                    while b'\n' in buffer:
                        line, _, buffer = buffer.partition(b'\n')
                        try:
                            value = json.loads(line.decode('utf-8'))
                            if isinstance(value, dict):
                                self.dispatch(value)
                                if value.get('type') == 'telemetry':
                                    last_data = time.monotonic()
                        except (json.JSONDecodeError, UnicodeDecodeError):
                            # Boot/health text and partial pre-connection lines are not telemetry.
                            pass
                    if len(buffer) > 131072:
                        buffer.clear()
                        self.serial_error = 'USB satırı çok uzun; ESP tam kaydıyla yedek uzlaştırılacak.'
                    if time.monotonic() - last_data > 12:
                        raise BridgeError('USB telemetrisi gelmiyor. Yeni firmware yüklü mü?')
            except Exception as exc:
                self.error = f'USB bağlantısı yok: {exc}'
            finally:
                self.connected = False
                if self.connection:
                    try:
                        self.connection.close()
                    except OSError:
                        pass
                self.connection = None
                self.fail_pending(self.error or 'USB bağlantısı kesildi; ESP kaydı devam eder.')
                with self.condition:
                    self.condition.notify_all()
            self.stop.wait(.7)

    def reconcile(self):
        while not self.stop.is_set():
            try:
                key, device, file_id, final = self.jobs.get(timeout=.5)
            except queue.Empty:
                continue
            for attempt in range(3):
                if key[0] != self.generation or not self.connected:
                    break
                item = None
                try:
                    item = self.download({'id': file_id})
                    if key[0] != self.generation or device != self.device:
                        break
                    self.backups.complete(device, item.name, item.file, final)
                    break
                except (BridgeError, OSError) as exc:
                    self.backups.error = f'PC tam yedeği bekliyor: {exc}. ESP dosyası korunuyor.'
                    if self.stop.wait(attempt + 1):
                        break
                finally:
                    if item and item.file:
                        item.file.close()

    def close(self):
        self.stop.set()
        self.fail_pending('USB yardımcısı kapatıldı; ESP kaydı devam eder.')
        for thread in self.threads:
            thread.join(3)
        self.backups.close()


class Handler(SimpleHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(ROOT / 'web'), **kwargs)

    @property
    def bridge(self):
        return self.server.bridge

    def json_reply(self, code, value):
        data = json.dumps(value, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header('Content-Type', 'application/json; charset=utf-8')
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        parsed = urlsplit(self.path)
        params = {k: v[-1] for k, v in parse_qs(parsed.query).items()}
        try:
            if parsed.path == '/api/pc/records':
                return self.json_reply(200, RecordCatalog(self.bridge.backups.root).list())
            if parsed.path == '/api/pc/record':
                path = RecordCatalog(self.bridge.backups.root).path(params.get('key', ''))
                with path.open('rb') as file:
                    size = os.fstat(file.fileno()).st_size
                    self.send_response(200)
                    self.send_header('Content-Type', 'text/plain; charset=utf-8')
                    self.send_header('Content-Length', str(size))
                    self.send_header('Cache-Control', 'no-store')
                    self.end_headers()
                    remaining = size
                    while remaining:
                        chunk = file.read(min(65536, remaining))
                        if not chunk:
                            break
                        self.wfile.write(chunk)
                        remaining -= len(chunk)
                return
            if parsed.path == '/telemetry-ws':
                return self.websocket()
            if parsed.path == '/api/data':
                return self.json_reply(200, self.bridge.state())
            if parsed.path == '/api/files':
                return self.json_reply(200, self.bridge.request('files').data)
            if parsed.path == '/api/record/download':
                item = self.bridge.download(params)
                try:
                    item.file.seek(0, 2)
                    size = item.file.tell()
                    item.file.seek(0)
                    self.send_response(200)
                    self.send_header('Content-Type', 'application/octet-stream' if item.encoding == 'hex' else 'text/plain; charset=utf-8')
                    self.send_header('Content-Disposition', "attachment; filename=record.txt; filename*=UTF-8''" + quote(item.name))
                    self.send_header('Content-Length', str(size))
                    self.end_headers()
                    shutil.copyfileobj(item.file, self.wfile)
                finally:
                    item.file.close()
                return
            if parsed.path.startswith('/api/'):
                return self.json_reply(404, {'error': 'İşlem bulunamadı.'})
            return super().do_GET()
        except BridgeError as exc:
            self.json_reply(exc.code, {'error': str(exc)})
        except FileNotFoundError:
            self.json_reply(404, {'error': 'Kayıt bulunamadı.'})
        except (BrokenPipeError, ConnectionResetError, TimeoutError):
            self.close_connection = True

    def do_POST(self):
        origin = self.headers.get('Origin')
        if origin and urlsplit(origin).netloc != self.headers.get('Host'):
            return self.json_reply(403, {'error': 'Bu işlem yerel USB arayüzünden yapılmalı.'})
        try:
            size = int(self.headers.get('Content-Length', '0'))
            if size < 0 or size > 8192:
                return self.json_reply(413, {'error': 'İstek çok uzun.'})
            parsed = urlsplit(self.path)
            params = parse_qs(parsed.query)
            params.update(parse_qs(self.rfile.read(size).decode()))
            params = {k: v[-1] for k, v in params.items()}
            operations = {'/api/record/start': 'start', '/api/record/stop': 'stop', '/api/record/delete': 'delete', '/api/settings': 'calibration', '/api/time': 'clock'}
            op = operations.get(parsed.path)
            if not op:
                return self.json_reply(404, {'error': 'İşlem bulunamadı.'})
            result = self.bridge.request(op, params).data
            if isinstance(result, dict):
                result.update(transport='usb', pc_backup_dir=str(self.bridge.backups.root.resolve()), pc_backup_error=self.bridge.backups.error)
            self.json_reply(200, result)
        except BridgeError as exc:
            self.json_reply(exc.code, {'error': str(exc)})
        except (ValueError, UnicodeDecodeError):
            self.json_reply(400, {'error': 'Geçersiz istek.'})
        except (BrokenPipeError, ConnectionResetError):
            self.close_connection = True

    def websocket(self):
        if self.headers.get('Upgrade', '').lower() != 'websocket':
            return self.json_reply(400, {'error': 'WebSocket gerekli.'})
        origin = self.headers.get('Origin')
        if origin and urlsplit(origin).netloc != self.headers.get('Host'):
            return self.json_reply(403, {'error': 'Yerel arayüz gerekli.'})
        key = self.headers.get('Sec-WebSocket-Key', '')
        accept = base64.b64encode(hashlib.sha1((key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest()).decode()
        self.send_response(101)
        self.send_header('Upgrade', 'websocket')
        self.send_header('Connection', 'Upgrade')
        self.send_header('Sec-WebSocket-Accept', accept)
        self.end_headers()
        self.wfile.flush()
        self.connection.settimeout(2)
        self.close_connection = True
        previous = -1
        try:
            while not self.bridge.stop.is_set():
                with self.bridge.condition:
                    self.bridge.condition.wait_for(lambda: self.bridge.revision != previous or self.bridge.stop.is_set(), timeout=.5)
                    previous = self.bridge.revision
                try:
                    state = self.bridge.state()
                except BridgeError:
                    return
                self.connection.sendall(ws_frame(json.dumps(state, ensure_ascii=False)))
        except (OSError, TimeoutError):
            return

    def log_message(self, fmt, *args):
        if args and '/api/data' in str(args[0]):
            return
        super().log_message(fmt, *args)


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', help='USB serial port, e.g. /dev/ttyACM0 or COM5; auto-detected otherwise')
    parser.add_argument('--http-port', type=int, default=8765)
    parser.add_argument('--backup-dir', type=Path, default=ROOT / 'records')
    parser.add_argument('--no-browser', action='store_true')
    parser.add_argument('--duration', type=float, help='Stop automatically after this many seconds (diagnostics)')
    args = parser.parse_args()
    bridge = Bridge(args.port, args.backup_dir)
    server = Server(('127.0.0.1', args.http_port), Handler)
    server.bridge = bridge
    bridge.start()
    url = f'http://localhost:{server.server_port}'
    print(f'USB arayüzü: {url}\nPC yedekleri: {args.backup_dir.resolve()}', flush=True)
    if not args.no_browser:
        import webbrowser
        webbrowser.open(url)
    if args.duration:
        timer = threading.Timer(args.duration, server.shutdown)
        timer.daemon = True
        timer.start()
    try:
        server.serve_forever(poll_interval=.2)
    except KeyboardInterrupt:
        pass
    finally:
        bridge.close()
        server.server_close()


if __name__ == '__main__':
    main()
