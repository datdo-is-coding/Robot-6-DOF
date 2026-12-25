"""Run with a display. No physical serial device is opened."""
import os
import pty
import tempfile
import time
import tkinter as tk
from unittest.mock import patch
from pathlib import Path

import monitor

def test_monitor():
    assert monitor.parse(b'MA730,20,65536,20,0') is None
    assert monitor.parse(b'MA730,10,65535,10,0\r') == (10, 65535, 10, 0)
    root = tk.Tk()
    root.attributes('-alpha', 0.0)
    master, slave = pty.openpty()
    with tempfile.TemporaryDirectory() as tmp, patch.object(monitor, 'ports', return_value=[os.ttyname(slave)]):
        app = monitor.Monitor(root)
        root.update()
        with patch.object(monitor.filedialog, 'asksaveasfilename', return_value=tmp+'/log.csv'):
            app.toggle_file()
        def pump():
            for _ in range(10):
                time.sleep(.012)
                root.update()
        os.write(master, b'bad\nMA730,10,32')
        pump()
        assert app.last is None
        os.write(master, b'768,10,0\nMA730,20,16384,20,0\n')
        pump()
        assert app.last == (20, 16384, 20, 0) and app.history[-1][1] == 90
        assert app.values[0]['text'] == '4096' or app.values[0]['text'] == 4096
        assert any(app.canvas.itemcget(i, 'text') == '90.00°'
                   for i in app.canvas.find_all() if app.canvas.type(i) == 'text')
        app.draw(time.monotonic()+2)
        assert app.values[0]['text'] == '—'
        app.toggle_file()
        assert '180.00000' in Path(tmp+'/log.csv').read_text()
        os.close(master)
        pump()
        assert app.port is None
        os.close(slave)
        master, slave = pty.openpty()
        monitor.ports.return_value = [os.ttyname(slave)]
        app.next_scan = 0
        pump()
        os.write(master, b'MA730,30,0,30,0\n')
        pump()
        assert app.last == (30, 0, 30, 0)
        app.close()
        os.close(master)
        os.close(slave)

if __name__ == '__main__':
    test_monitor()
    print('PTY, CSV and reconnect OK')
