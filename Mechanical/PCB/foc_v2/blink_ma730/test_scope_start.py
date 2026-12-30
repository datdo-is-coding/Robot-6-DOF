"""Click Start in both USB states with a simulated board. No real port access."""
import tempfile
import time
import tkinter as tk
from pathlib import Path
from unittest.mock import patch
import foc_scope as fs
from test_servo_usb import Device,START,STOP,CHECK


def check():
    root=tk.Tk()
    app=fs.Scope(root)
    def until(condition):
        end=time.monotonic()+3
        while time.monotonic()<end:
            root.update()
            if condition():
                return
            time.sleep(.01)
        raise RuntimeError(app.status)
    try:
        with tempfile.TemporaryDirectory() as tmp, patch.object(fs,'BASE',Path(tmp)):
            for mode,connected,enter in ((3,False,False),(3,True,False),(3,False,True),(3,True,True),
                                         (2,False,True),(2,True,True)):
                app.select_mode(mode)
                device=Device()
                with patch('servo_usb.CDC',return_value=device):
                    until(lambda:app.chart.winfo_width()>500)
                    if connected:
                        app.prepare_btn.invoke()
                        until(lambda:app.idle_connected)
                    assert not device.commands
                    button=app.start_btn
                    assert str(button['state'])=='normal'
                    if enter:
                        entry=app.fields[0]
                        entry.delete(0,'end')
                        entry.insert(0,'120' if mode==3 else '-45')
                        entry.focus_force()
                        root.update()
                        entry.event_generate('<Return>')
                    else:
                        for event in ('<Enter>','<ButtonPress-1>','<ButtonRelease-1>'):
                            button.event_generate(event,x=12,y=10)
                            root.update()
                    until(lambda:len(app.rows)>=6)
                    if mode==2:
                        assert app.cfg[0]==2 and device.goal==-45
                    assert device.commands[:2]==[CHECK,START]
                    entry=app.fields[0]
                    entry.delete(0,'end')
                    entry.insert(0,str((180 if connected else 250) if mode==3 else 90))
                    entry.focus_force()
                    root.update()
                    entry.event_generate('<Return>')
                    until(lambda:not app.wait_ack and app.cfg[1]==int(entry.get()) and app.rows[-1][17]==app.cfg[1])
                    if enter and mode==3:
                        entry.delete(0,'end')
                        entry.insert(0,'0')
                        entry.event_generate('<Return>')
                    else:
                        root.event_generate('<Escape>')
                    until(lambda:app.session is None)
                    assert STOP in device.commands and device.commands.count(START)==1
                    assert str(button['state'])=='normal'
                    print('OK',mode,connected,app.status)
    finally:
        app.close()


if __name__=='__main__':
    check()
