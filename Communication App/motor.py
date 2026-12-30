"""SF-Motion Control GUI — redesigned intuitive desktop app for F405-foc / SF-Motion."""

import os

# Must run before importing pyqtgraph when both PyQt5 and PyQt6 are installed.
os.environ.setdefault("PYQTGRAPH_QT_LIB", "PyQt5")

import csv
import json
import math
import queue
import struct
import sys
import threading
import time
import traceback
import contextlib
import io
from collections import deque
from pathlib import Path

import numpy as np
import pyqtgraph as pg
import serial
import serial.tools.list_ports
from PyQt5 import QtCore, QtGui, QtWidgets

APP_DIR = Path(__file__).resolve().parent
REGISTERS_PATH = APP_DIR / "SFMotionRegisters.json"

FRAME_HEADER = b"\xA5\xA5"
MAX_STREAM_CHANNELS = 10

COM_RESPONSE = 0x00
COM_READ = 0x01
COM_WRITE = 0x02
COM_ENABLE_STREAMING = 0x03
COM_DISABLE_STREAMING = 0x04
COM_STREAMING = 0x05

MODE_TORQUE = 0
MODE_SPEED = 1
MODE_POSITION = 2
MODE_CALIB = 3
MODE_AUDIO = 4
MODE_VOLTAGE = 5
MODE_DISABLE = 6
MODE_IMPEDANCE = 7

MODE_NAMES = {
    MODE_TORQUE: "Torque (Dòng)",
    MODE_SPEED: "Speed (Tốc độ)",
    MODE_POSITION: "Position (Vị trí)",
    MODE_CALIB: "Calib Encoder",
    MODE_AUDIO: "Audio",
    MODE_VOLTAGE: "Voltage (Open-loop)",
    MODE_DISABLE: "DISABLE",
    MODE_IMPEDANCE: "Impedance",
}

FOC_MODES = [
    (0, "Sensored (MA730)"),
    (1, "Sensorless (SMO + HFI)"),
    (2, "Sensorless (SMO + HFI New)"),
    (3, "Hybrid"),
]

CHANNEL_COLORS = [
    "#38bdf8", "#f97316", "#22c55e", "#e879f9", "#facc15",
    "#fb7185", "#2dd4bf", "#a78bfa", "#fbbf24", "#94a3b8",
]

STREAM_PRESETS = [
    ("Dòng (Iq/Id/Ref)", ["is_ref", "iq", "id"]),
    ("Tốc độ", ["rpm_ref", "actual_rpm"]),
    ("Vị trí", ["pos_ref", "actual_angle"]),
    ("Pha (Ia/Ib/Ic)", ["ia", "ib", "ic"]),
    ("Áp / Vbus", ["v_bus", "vd", "vq"]),
]

DARK_QSS = """
QMainWindow, QWidget {
    background-color: #11161d;
    color: #e2e8f0;
    font-family: "Segoe UI", "Inter", "Noto Sans", sans-serif;
    font-size: 12px;
}
QToolBar {
    background-color: #161d27;
    border-bottom: 1px solid #263141;
    padding: 4px 8px;
    spacing: 8px;
}
QToolBar QLabel, QGroupBox QLabel, QGroupBox QCheckBox {
    background-color: transparent;
}
QGroupBox {
    background-color: #161d27;
    border: 1px solid #263141;
    border-radius: 6px;
    margin-top: 10px;
    padding: 10px 8px 8px 8px;
    font-weight: 600;
    color: #cbd5e1;
}
QGroupBox::title {
    subcontrol-origin: margin;
    left: 10px;
    padding: 0 4px;
    color: #93c5fd;
}
QTabWidget::pane {
    border: 1px solid #263141;
    border-radius: 6px;
    background-color: #11161d;
}
QTabBar::tab {
    background-color: #161d27;
    color: #94a3b8;
    border: 1px solid #263141;
    border-bottom: none;
    padding: 7px 12px;
    margin-right: 2px;
    border-top-left-radius: 5px;
    border-top-right-radius: 5px;
    font-weight: 600;
}
QTabBar::tab:selected {
    background-color: #1e293b;
    color: #f8fafc;
    border-color: #3b82f6;
}
QPushButton {
    background-color: #1e293b;
    border: 1px solid #334155;
    border-radius: 5px;
    padding: 5px 10px;
    color: #e2e8f0;
    font-weight: 500;
}
QPushButton:hover { background-color: #283548; border-color: #475569; }
QPushButton:pressed { background-color: #0f172a; }
QPushButton:disabled { color: #64748b; background-color: #151b23; border-color: #232c38; }
QPushButton:checked {
    background-color: #2563eb;
    border-color: #60a5fa;
    color: #ffffff;
    font-weight: 600;
}
QPushButton#stopBtn {
    background-color: #dc2626;
    border: 1px solid #f87171;
    color: #ffffff;
    font-weight: 700;
    padding: 6px 16px;
    font-size: 13px;
}
QPushButton#stopBtn:hover { background-color: #ef4444; }
QPushButton#connectBtn {
    background-color: #0f766e;
    border: 1px solid #14b8a6;
    color: #ffffff;
    font-weight: 600;
    padding: 5px 14px;
}
QPushButton#connectBtn:hover { background-color: #14b8a6; }
QPushButton#primaryBtn {
    background-color: #1d4ed8;
    border: 1px solid #3b82f6;
    color: #ffffff;
    font-weight: 600;
}
QPushButton#primaryBtn:hover { background-color: #2563eb; }
QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QPlainTextEdit {
    background-color: #0d1218;
    border: 1px solid #2c384a;
    border-radius: 4px;
    padding: 4px 6px;
    color: #f1f5f9;
    selection-background-color: #2563eb;
}
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
    border-color: #3b82f6;
}
QSpinBox::up-button, QDoubleSpinBox::up-button,
QSpinBox::down-button, QDoubleSpinBox::down-button {
    background-color: #1e293b;
    border-left: 1px solid #2c384a;
    width: 16px;
}
QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover,
QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover {
    background-color: #334155;
}
QComboBox QAbstractItemView {
    background-color: #161d27;
    color: #f1f5f9;
    selection-background-color: #2563eb;
    border: 1px solid #334155;
}
QSlider::groove:horizontal {
    height: 6px;
    background: #263141;
    border-radius: 3px;
}
QSlider::handle:horizontal {
    background: #38bdf8;
    border: 1px solid #0284c7;
    width: 14px;
    margin: -5px 0;
    border-radius: 7px;
}
QSlider::sub-page:horizontal {
    background: #2563eb;
    border-radius: 3px;
}
QProgressBar {
    background-color: #0d1218;
    border: 1px solid #2c384a;
    border-radius: 4px;
    text-align: center;
    height: 16px;
}
QProgressBar::chunk {
    background-color: #22c55e;
    border-radius: 3px;
}
QStatusBar {
    background-color: #161d27;
    border-top: 1px solid #263141;
    color: #94a3b8;
}
QScrollArea { border: none; background: transparent; }
QCheckBox { spacing: 5px; }
QCheckBox::indicator {
    width: 14px;
    height: 14px;
    border: 1px solid #475569;
    border-radius: 3px;
    background-color: #0d1218;
}
QCheckBox::indicator:checked {
    background-color: #2563eb;
    border-color: #60a5fa;
}
"""


class SerialWorker(QtCore.QThread):
    stream_sample = QtCore.pyqtSignal(int, float)  # address, value
    connection_lost = QtCore.pyqtSignal(str)

    def __init__(self, ser, parent=None):
        super().__init__(parent)
        self.ser = ser
        self.running = True
        self.buf = bytearray()
        self.resp_queue = queue.Queue()
        self.tx_lock = threading.Lock()
        self._errors = 0

    def run(self):
        while self.running:
            try:
                waiting = self.ser.in_waiting
                if waiting > 0:
                    data = self.ser.read(waiting)
                    if data:
                        self.buf.extend(data)
                        self._parse()
                        self._errors = 0
                else:
                    time.sleep(0.001)
            except (serial.SerialException, OSError) as exc:
                self._errors += 1
                if self._errors >= 5:
                    self.connection_lost.emit(str(exc))
                    break
                time.sleep(0.05)

    def _parse(self):
        while len(self.buf) >= 3:
            idx = self.buf.find(FRAME_HEADER)
            if idx < 0:
                # Keep trailing 0xA5 in case header splits across reads.
                self.buf = self.buf[-1:] if self.buf.endswith(b"\xA5") else bytearray()
                return
            if idx > 0:
                del self.buf[:idx]
            if len(self.buf) < 3:
                return
            plen = self.buf[2]
            total = 3 + plen
            if len(self.buf) < total:
                return
            payload = bytes(self.buf[3:total])
            del self.buf[:total]
            if plen < 3:
                continue
            com_type, node_id, addr = payload[0], payload[1], payload[2]
            data = payload[3:]
            if com_type == COM_RESPONSE:
                self.resp_queue.put((node_id, addr, data))
            elif com_type == COM_STREAMING and len(data) == 4:
                val = struct.unpack("<f", data)[0]
                if math.isfinite(val):
                    self.stream_sample.emit(addr, val)

    def stop(self):
        self.running = False
        self.wait(1000)


class SFMClient:
    """Thread-safe SF-Motion binary protocol client backed by SFMotionRegisters.json."""

    def __init__(self, json_path=REGISTERS_PATH):
        with open(json_path, "r", encoding="utf-8") as f:
            raw = json.load(f)["registers"]
        self.regs_by_addr = {r["address"]: r for r in raw}
        self.regs_by_name = {r["name"]: r for r in raw}
        self.stream_regs = [r for r in raw if r["streaming"]]
        self.ser = None
        self.worker = None
        self.node_id = 0
        self._req_lock = threading.Lock()
        self._create_api()

    def _create_api(self):
        for r in self.regs_by_name.values():
            name = r["name"]
            if r["read"]:
                setattr(self, f"get_{name}", lambda n=name: self.read(n))
            if r["write"]:
                setattr(self, f"set_{name}", lambda val=None, n=name: self.write(n, val))

    @property
    def connected(self):
        return self.ser is not None and self.ser.is_open and self.worker is not None

    def connect(self, port, baudrate, node_id, on_stream, on_lost):
        self.disconnect()
        self.node_id = int(node_id)
        self.ser = serial.Serial(port, int(baudrate), timeout=0.01, write_timeout=0.5)
        self.ser.reset_input_buffer()
        self.worker = SerialWorker(self.ser)
        self.worker.stream_sample.connect(on_stream)
        self.worker.connection_lost.connect(on_lost)
        self.worker.start()

    def disconnect(self):
        if self.worker is not None:
            self.worker.stop()
            self.worker = None
        if self.ser is not None:
            try:
                self.ser.close()
            except Exception:
                pass
            self.ser = None

    def _transact(self, com_type, addr, data=b"", timeout=0.4):
        if not self.connected:
            raise RuntimeError("Chưa kết nối thiết bị")
        payload = bytes([com_type, self.node_id & 0xFF, addr & 0xFF]) + data
        frame = FRAME_HEADER + bytes([len(payload)]) + payload
        with self._req_lock:
            while not self.worker.resp_queue.empty():
                try:
                    self.worker.resp_queue.get_nowait()
                except queue.Empty:
                    break
            with self.worker.tx_lock:
                self.ser.write(frame)
            deadline = time.monotonic() + timeout
            while True:
                rem = deadline - time.monotonic()
                if rem <= 0:
                    raise TimeoutError(f"Timeout khi gọi addr={addr}")
                try:
                    rnid, raddr, rdata = self.worker.resp_queue.get(timeout=rem)
                except queue.Empty as exc:
                    raise TimeoutError(f"Timeout khi gọi addr={addr}") from exc
                if rnid == (self.node_id & 0xFF) and raddr == (addr & 0xFF):
                    return rdata

    def get_version(self):
        data = self._transact(COM_READ, 1)
        if len(data) != 3:
            raise RuntimeError(f"Version không hợp lệ ({len(data)} byte)")
        return struct.unpack("<3B", data)

    def _resolve(self, reg):
        if isinstance(reg, str):
            return self.regs_by_name[reg]
        return self.regs_by_addr[int(reg)]

    def read(self, reg, timeout=0.4):
        r = self._resolve(reg)
        fmt = r["format"]
        data = self._transact(COM_READ, r["address"], timeout=timeout)
        sz = struct.calcsize(fmt)
        if len(data) != sz:
            raise RuntimeError(f"Đọc {r['name']}: mong đợi {sz}B, nhận {len(data)}B")
        return struct.unpack(fmt, data)[0]

    def write(self, reg, value=None, timeout=None):
        r = self._resolve(reg)
        fmt = r["format"]
        data = b"" if fmt is None else struct.pack(fmt, value)
        if timeout is None:
            timeout = 5.0 if r["name"] == "save_config" else 0.4
        resp = self._transact(COM_WRITE, r["address"], data, timeout=timeout)
        if len(resp) != 1:
            raise RuntimeError(f"Ghi {r['name']}: phản hồi sai độ dài")
        status = struct.unpack("<b", resp)[0]
        if status != 0:
            raise RuntimeError(f"Thiết bị trả lỗi {status} khi ghi {r['name']}")
        return True

    def set_streaming(self, name, enabled):
        r = self._resolve(name)
        cmd = COM_ENABLE_STREAMING if enabled else COM_DISABLE_STREAMING
        resp = self._transact(cmd, r["address"])
        if len(resp) != 1:
            return False
        return struct.unpack("<b", resp)[0] == 0


def make_spin(lo, hi, step, dec=3, suffix="", val=0.0):
    w = QtWidgets.QDoubleSpinBox()
    w.setRange(lo, hi)
    w.setSingleStep(step)
    w.setDecimals(dec)
    if suffix:
        w.setSuffix(f" {suffix}")
    w.setValue(val)
    w.setKeyboardTracking(False)
    return w


def make_int_spin(lo, hi, val=0, suffix=""):
    w = QtWidgets.QSpinBox()
    w.setRange(lo, hi)
    w.setValue(val)
    if suffix:
        w.setSuffix(f" {suffix}")
    return w


class PillLabel(QtWidgets.QFrame):
    def __init__(self, title, initial="—"):
        super().__init__()
        self.setStyleSheet(
            "QFrame { background:#0d1218; border:1px solid #263141; border-radius:5px; }"
            "QLabel { border:none; background:transparent; }"
        )
        lay = QtWidgets.QHBoxLayout(self)
        lay.setContentsMargins(8, 3, 8, 3)
        lay.setSpacing(6)
        t = QtWidgets.QLabel(title)
        t.setStyleSheet("color:#64748b; font-size:11px; font-weight:600;")
        self.val = QtWidgets.QLabel(initial)
        self.val.setStyleSheet("color:#f8fafc; font-size:12px; font-weight:700;")
        lay.addWidget(t)
        lay.addWidget(self.val)

    def set_value(self, text, color=None):
        self.val.setText(text)
        if color:
            self.val.setStyleSheet(f"color:{color}; font-size:12px; font-weight:700;")


class SFMotionApp(QtWidgets.QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("SF-Motion Control Center (foc_v2)")
        self.resize(1380, 820)

        self.client = SFMClient()
        self.current_mode = MODE_DISABLE
        self.max_points = 1000
        self.active_streams = {}  # addr -> dict(name, color, curve, y, x, label)
        self.stream_counter = 0
        self.stream_t0 = time.monotonic()
        self.paused = False
        self.fps_count = 0
        self.fps_val = 0
        self.latest_values = {}
        self.comm_state = None  # dict for non-blocking self-commissioning FSM
        self._slider_pending = False
        self._updating_slider = False
        self._updating_mode_ui = False

        self.console_ns = {"app": self, "motor": self.client, "np": np}

        self._build_ui()
        self._refresh_ports()
        self._update_setpoint_ui(MODE_DISABLE)

        # Redraw plot at ~30 FPS.
        self.plot_timer = QtCore.QTimer(self)
        self.plot_timer.timeout.connect(self._redraw_plot)
        self.plot_timer.start(33)

        self.fps_timer = QtCore.QTimer(self)
        self.fps_timer.timeout.connect(self._update_fps)
        self.fps_timer.start(1000)

        # Low-rate header telemetry poll (paused during commissioning).
        self.poll_timer = QtCore.QTimer(self)
        self.poll_timer.timeout.connect(self._poll_status)
        self.poll_timer.start(250)

        # Rate-limit slider drags to <= 20 Hz.
        self.slider_timer = QtCore.QTimer(self)
        self.slider_timer.setInterval(50)
        self.slider_timer.timeout.connect(self._flush_slider)
        self.slider_timer.start()

        # Self-commissioning non-blocking state machine.
        self.comm_timer = QtCore.QTimer(self)
        self.comm_timer.setInterval(200)
        self.comm_timer.timeout.connect(self._comm_tick)

        # Global emergency STOP shortcuts.
        QtWidgets.QShortcut(QtGui.QKeySequence("Escape"), self, activated=self.emergency_stop)
        QtWidgets.QShortcut(QtGui.QKeySequence("F12"), self, activated=self.emergency_stop)

    # ------------------------------------------------------------------ UI
    def _build_ui(self):
        tb = QtWidgets.QToolBar("Kết nối")
        tb.setMovable(False)
        self.addToolBar(tb)

        tb.addWidget(QtWidgets.QLabel("Cổng:"))
        self.port_combo = QtWidgets.QComboBox()
        self.port_combo.setMinimumWidth(210)
        tb.addWidget(self.port_combo)

        self.refresh_btn = QtWidgets.QPushButton("Làm mới")
        self.refresh_btn.clicked.connect(self._refresh_ports)
        tb.addWidget(self.refresh_btn)

        tb.addWidget(QtWidgets.QLabel("Baud:"))
        self.baud_combo = QtWidgets.QComboBox()
        self.baud_combo.addItems(["115200", "230400", "460800", "921600"])
        self.baud_combo.setCurrentText("115200")
        tb.addWidget(self.baud_combo)

        tb.addWidget(QtWidgets.QLabel("Node:"))
        self.node_spin = make_int_spin(0, 255, 0)
        self.node_spin.setFixedWidth(58)
        tb.addWidget(self.node_spin)

        self.connect_btn = QtWidgets.QPushButton("Kết nối")
        self.connect_btn.setObjectName("connectBtn")
        self.connect_btn.clicked.connect(self._toggle_connect)
        tb.addWidget(self.connect_btn)

        self.fw_label = QtWidgets.QLabel("FW: —")
        self.fw_label.setStyleSheet("color:#94a3b8; font-weight:600; padding:0 6px;")
        tb.addWidget(self.fw_label)

        spacer = QtWidgets.QWidget()
        spacer.setStyleSheet("background: transparent;")
        spacer.setSizePolicy(QtWidgets.QSizePolicy.Expanding, QtWidgets.QSizePolicy.Preferred)
        tb.addWidget(spacer)

        self.stop_btn = QtWidgets.QPushButton("■  STOP / DISABLE  (Esc)")
        self.stop_btn.setObjectName("stopBtn")
        self.stop_btn.clicked.connect(self.emergency_stop)
        tb.addWidget(self.stop_btn)

        central = QtWidgets.QWidget()
        self.setCentralWidget(central)
        root = QtWidgets.QVBoxLayout(central)
        root.setContentsMargins(8, 6, 8, 6)
        root.setSpacing(6)

        # Telemetry header pills
        pills = QtWidgets.QHBoxLayout()
        pills.setSpacing(8)
        self.pill_mode = PillLabel("MODE", "DISABLE")
        self.pill_vbus = PillLabel("VBUS", "— V")
        self.pill_rpm = PillLabel("RPM", "—")
        self.pill_angle = PillLabel("GÓC", "— °")
        self.pill_iq = PillLabel("IQ", "— A")
        self.pill_id = PillLabel("ID", "— A")
        for p in (self.pill_mode, self.pill_vbus, self.pill_rpm, self.pill_angle):
            pills.addWidget(p)
        self.zero_angle_btn = QtWidgets.QPushButton("Xóa góc (0°)")
        self.zero_angle_btn.setToolTip("Đặt lại góc hiện tại về 0.0° (cũng tự động chạy khi chuyển sang Position)")
        self.zero_angle_btn.clicked.connect(self._zero_angle)
        pills.addWidget(self.zero_angle_btn)
        for p in (self.pill_iq, self.pill_id):
            pills.addWidget(p)
        pills.addStretch()
        self.stream_count_lbl = QtWidgets.QLabel("Stream: 0/10")
        self.stream_count_lbl.setStyleSheet("color:#94a3b8; font-weight:600;")
        pills.addWidget(self.stream_count_lbl)
        root.addLayout(pills)

        splitter = QtWidgets.QSplitter(QtCore.Qt.Horizontal)
        root.addWidget(splitter, 1)

        # Left panel: tabbed controls
        self.tabs = QtWidgets.QTabWidget()
        self.tabs.setMinimumWidth(400)
        self.tabs.setMaximumWidth(500)
        self.tabs.addTab(self._wrap_scroll(self._build_control_tab()), "Điều khiển")
        self.tabs.addTab(self._wrap_scroll(self._build_setup_tab()), "Cài đặt")
        self.tabs.addTab(self._wrap_scroll(self._build_pid_tab()), "PID")
        self.tabs.addTab(self._build_console_tab(), "Console")
        splitter.addWidget(self.tabs)

        # Right panel: live plot
        right = QtWidgets.QWidget()
        rlay = QtWidgets.QVBoxLayout(right)
        rlay.setContentsMargins(0, 0, 0, 0)
        rlay.setSpacing(6)

        # Preset strip
        preset_row = QtWidgets.QHBoxLayout()
        preset_row.setSpacing(5)
        lbl = QtWidgets.QLabel("Preset:")
        lbl.setStyleSheet("color:#94a3b8; font-weight:600;")
        preset_row.addWidget(lbl)
        for label, chans in STREAM_PRESETS:
            b = QtWidgets.QPushButton(label)
            b.clicked.connect(lambda _=False, c=chans: self._apply_stream_preset(c))
            preset_row.addWidget(b)
        clear_stream_btn = QtWidgets.QPushButton("Tắt hết")
        clear_stream_btn.clicked.connect(self._clear_streams)
        preset_row.addWidget(clear_stream_btn)
        preset_row.addStretch()
        self.drawer_btn = QtWidgets.QPushButton("Chọn kênh ▾")
        self.drawer_btn.setCheckable(True)
        self.drawer_btn.toggled.connect(self._toggle_channel_drawer)
        preset_row.addWidget(self.drawer_btn)
        rlay.addLayout(preset_row)

        # Collapsible channel checkbox grid (all 27 streamable registers)
        self.channel_drawer = QtWidgets.QGroupBox("Kênh streaming (tối đa 10 kênh @ 100 Hz)")
        grid = QtWidgets.QGridLayout(self.channel_drawer)
        grid.setHorizontalSpacing(10)
        grid.setVerticalSpacing(4)
        self.channel_checks = {}
        for i, r in enumerate(self.client.stream_regs):
            cb = QtWidgets.QCheckBox(r["name"])
            cb.toggled.connect(lambda checked, nm=r["name"], w=cb: self._on_channel_toggled(nm, checked, w))
            grid.addWidget(cb, i // 5, i % 5)
            self.channel_checks[r["name"]] = cb
        self.channel_drawer.setVisible(False)
        rlay.addWidget(self.channel_drawer)

        # Plot widget (raster mode avoids Wayland OpenGL blank frames)
        pg.setConfigOptions(antialias=True)
        self.plot = pg.PlotWidget()
        self.plot.setBackground("#0d1218")
        self.plot.showGrid(x=True, y=True, alpha=0.22)
        self.plot.getAxis("left").setTextPen("#cbd5e1")
        self.plot.getAxis("bottom").setTextPen("#cbd5e1")
        self.plot.setLabel("left", "Giá trị")
        self.plot.setLabel("bottom", "Thời gian (s)")
        self.legend = self.plot.addLegend(offset=(12, 12), brush=pg.mkBrush(13, 18, 24, 195), pen=pg.mkPen("#263141"))
        rlay.addWidget(self.plot, 1)

        # Live values strip under plot
        self.readout_bar = QtWidgets.QHBoxLayout()
        self.readout_bar.setSpacing(10)
        self.readout_bar.addStretch()
        rlay.addLayout(self.readout_bar)

        # Plot toolbar
        pc = QtWidgets.QHBoxLayout()
        self.pause_btn = QtWidgets.QPushButton("Tạm dừng")
        self.pause_btn.setCheckable(True)
        self.pause_btn.toggled.connect(self._toggle_pause)
        pc.addWidget(self.pause_btn)

        clr_btn = QtWidgets.QPushButton("Xoá đồ thị")
        clr_btn.clicked.connect(self._clear_plot)
        pc.addWidget(clr_btn)

        self.auto_range_cb = QtWidgets.QCheckBox("Auto Y")
        self.auto_range_cb.setChecked(True)
        pc.addWidget(self.auto_range_cb)

        pc.addWidget(QtWidgets.QLabel("Lọc hiển thị:"))
        self.smooth_combo = QtWidgets.QComboBox()
        self.smooth_combo.addItem("Tắt (Raw)", 1.0)
        self.smooth_combo.addItem("Nhẹ", 0.30)
        self.smooth_combo.addItem("Vừa", 0.12)
        self.smooth_combo.addItem("Mạnh", 0.04)
        self.smooth_combo.setCurrentIndex(1)
        pc.addWidget(self.smooth_combo)

        pc.addWidget(QtWidgets.QLabel("Số mẫu:"))
        self.window_combo = QtWidgets.QComboBox()
        self.window_combo.addItems(["200", "500", "1000", "2000"])
        self.window_combo.setCurrentText("1000")
        self.window_combo.currentTextChanged.connect(self._change_window)
        pc.addWidget(self.window_combo)

        export_btn = QtWidgets.QPushButton("Xuất CSV")
        export_btn.clicked.connect(self._export_csv)
        pc.addWidget(export_btn)

        pc.addStretch()
        self.plot_info = QtWidgets.QLabel("Samples: 0 | FPS: 0")
        self.plot_info.setStyleSheet("color:#94a3b8;")
        pc.addWidget(self.plot_info)
        rlay.addLayout(pc)

        splitter.addWidget(right)
        splitter.setSizes([430, 930])

        self.status_lbl = QtWidgets.QLabel("Chưa kết nối — hãy cắm cáp USB vào board foc_v2")
        self.statusBar().addWidget(self.status_lbl)

    def _wrap_scroll(self, widget):
        sa = QtWidgets.QScrollArea()
        sa.setWidgetResizable(True)
        sa.setWidget(widget)
        return sa

    def _build_control_tab(self):
        w = QtWidgets.QWidget()
        lay = QtWidgets.QVBoxLayout(w)
        lay.setSpacing(8)

        # Mode selector buttons
        mg = QtWidgets.QGroupBox("Chế độ điều khiển (motor_mode)")
        ml = QtWidgets.QGridLayout(mg)
        self.mode_buttons = {}
        self.mode_group = QtWidgets.QButtonGroup(self)
        self.mode_group.setExclusive(True)
        specs = [
            (MODE_DISABLE, "DISABLE (6)", 0, 0),
            (MODE_TORQUE, "Torque / Dòng (0)", 0, 1),
            (MODE_SPEED, "Speed / Tốc độ (1)", 1, 0),
            (MODE_POSITION, "Position / Vị trí (2)", 1, 1),
            (MODE_IMPEDANCE, "Impedance (7)", 2, 0),
            (MODE_VOLTAGE, "Voltage / Open-loop (5)", 2, 1),
        ]
        for mode, text, r, c in specs:
            b = QtWidgets.QPushButton(text)
            b.setCheckable(True)
            b.setMinimumHeight(34)
            b.clicked.connect(lambda _=False, m=mode: self._set_mode(m))
            self.mode_group.addButton(b, mode)
            self.mode_buttons[mode] = b
            ml.addWidget(b, r, c)
        self.mode_buttons[MODE_DISABLE].setChecked(True)
        lay.addWidget(mg)

        # Dynamic setpoint card
        self.sp_group = QtWidgets.QGroupBox("Setpoint")
        sl = QtWidgets.QVBoxLayout(self.sp_group)
        top = QtWidgets.QHBoxLayout()
        self.sp_label = QtWidgets.QLabel("Chế độ DISABLE — MOSFET đang tắt")
        self.sp_label.setStyleSheet("color:#94a3b8;")
        sl.addWidget(self.sp_label)

        self.sp_spin = make_spin(-1000, 1000, 1.0, 2)
        self.sp_spin.setMinimumWidth(140)
        self.sp_spin.valueChanged.connect(self._on_sp_spin_changed)
        top.addWidget(self.sp_spin)

        send_sp = QtWidgets.QPushButton("Gửi")
        send_sp.setObjectName("primaryBtn")
        send_sp.clicked.connect(self._send_setpoint_now)
        top.addWidget(send_sp)

        zero_sp = QtWidgets.QPushButton("Về 0")
        zero_sp.clicked.connect(lambda: self._apply_quick_sp(0.0))
        top.addWidget(zero_sp)
        sl.addLayout(top)

        self.sp_slider = QtWidgets.QSlider(QtCore.Qt.Horizontal)
        self.sp_slider.setRange(-1000, 1000)
        self.sp_slider.valueChanged.connect(self._on_sp_slider_changed)
        sl.addWidget(self.sp_slider)

        self.live_send_cb = QtWidgets.QCheckBox("Tự gửi liên tục khi kéo thanh trượt")
        self.live_send_cb.setChecked(True)
        sl.addWidget(self.live_send_cb)

        self.quick_row = QtWidgets.QHBoxLayout()
        sl.addLayout(self.quick_row)

        # Extra Vd box shown only in Voltage mode
        self.vd_row_widget = QtWidgets.QWidget()
        vl = QtWidgets.QHBoxLayout(self.vd_row_widget)
        vl.setContentsMargins(0, 4, 0, 0)
        vl.addWidget(QtWidgets.QLabel("Vd (V):"))
        self.vd_spin = make_spin(-6.0, 6.0, 0.1, 2, "V", 0.0)
        vl.addWidget(self.vd_spin)
        vd_btn = QtWidgets.QPushButton("Gửi Vd")
        vd_btn.clicked.connect(lambda: self._safe_write("vd", self.vd_spin.value()))
        vl.addWidget(vd_btn)
        self.vd_row_widget.setVisible(False)
        sl.addWidget(self.vd_row_widget)
        lay.addWidget(self.sp_group)

        # S-Curve motion card
        sg = QtWidgets.QGroupBox("Chuyển động S-Curve (Position)")
        sgl = QtWidgets.QGridLayout(sg)
        self.sc_target = make_spin(-36000, 36000, 15, 1, "°", 90.0)
        self.sc_vmax = make_spin(1, 50000, 100, 0, "°/s", 720.0)
        self.sc_amax = make_spin(1, 500000, 500, 0, "°/s²", 5000.0)
        self.sc_jmax = make_spin(1, 5000000, 5000, 0, "°/s³", 50000.0)
        sgl.addWidget(QtWidgets.QLabel("Vị trí đích:"), 0, 0); sgl.addWidget(self.sc_target, 0, 1)
        sgl.addWidget(QtWidgets.QLabel("V max:"), 1, 0); sgl.addWidget(self.sc_vmax, 1, 1)
        sgl.addWidget(QtWidgets.QLabel("A max:"), 2, 0); sgl.addWidget(self.sc_amax, 2, 1)
        sgl.addWidget(QtWidgets.QLabel("J max:"), 3, 0); sgl.addWidget(self.sc_jmax, 3, 1)
        sc_row = QtWidgets.QHBoxLayout()
        sc_btn = QtWidgets.QPushButton("Chạy S-Curve")
        sc_btn.setObjectName("primaryBtn")
        sc_btn.clicked.connect(self._run_s_curve)
        sc_zero_btn = QtWidgets.QPushButton("Xóa góc = 0°")
        sc_zero_btn.clicked.connect(self._zero_angle)
        sc_row.addWidget(sc_btn, 1)
        sc_row.addWidget(sc_zero_btn)
        sgl.addLayout(sc_row, 4, 0, 1, 2)
        lay.addWidget(sg)

        # FOC mode card
        fg = QtWidgets.QGroupBox("Thuật toán FOC (foc_mode)")
        fl = QtWidgets.QHBoxLayout(fg)
        self.foc_combo = QtWidgets.QComboBox()
        for val, label in FOC_MODES:
            self.foc_combo.addItem(label, val)
        fl.addWidget(self.foc_combo, 1)
        f_btn = QtWidgets.QPushButton("Áp dụng")
        f_btn.clicked.connect(lambda: self._safe_write("foc_mode", self.foc_combo.currentData()))
        fl.addWidget(f_btn)
        lay.addWidget(fg)

        hint = QtWidgets.QLabel(
            "Mẹo: Chạy Cài đặt → Calib Encoder trước khi vào Torque / Speed / Position. "
            "Nhấn Esc bất cứ lúc nào để STOP ngay."
        )
        hint.setWordWrap(True)
        hint.setStyleSheet("color:#94a3b8; font-size:11px; padding:2px;")
        lay.addWidget(hint)
        lay.addStretch()
        return w

    def _build_setup_tab(self):
        w = QtWidgets.QWidget()
        lay = QtWidgets.QVBoxLayout(w)
        lay.setSpacing(8)

        # Motor parameters
        mg = QtWidgets.QGroupBox("Thông số động cơ")
        gl = QtWidgets.QGridLayout(mg)
        self.mp_poles = make_int_spin(1, 50, 14)
        self.mp_limit_i = make_spin(0.1, 30.0, 0.1, 2, "A", 2.0)
        self.mp_kv = make_spin(0.0, 5000.0, 10.0, 1, "", 130.0)
        self.mp_gear = make_spin(0.01, 200.0, 0.1, 3, "", 1.0)
        self.mp_rs = make_spin(0.0, 100.0, 0.01, 4, "Ω", 0.0)
        self.mp_ld_mh = make_spin(0.0, 500.0, 0.05, 4, "mH", 0.0)
        self.mp_lq_mh = make_spin(0.0, 500.0, 0.05, 4, "mH", 0.0)
        self.mp_flux = make_spin(0.0, 10.0, 0.001, 5, "Wb", 0.0)

        rows = [
            ("Số cặp cực (PM6010=14):", self.mp_poles),
            ("Giới hạn dòng (limit_current):", self.mp_limit_i),
            ("KV:", self.mp_kv),
            ("Tỷ số truyền (gear_ratio):", self.mp_gear),
            ("Điện trở pha Rs:", self.mp_rs),
            ("Điện cảm Ld:", self.mp_ld_mh),
            ("Điện cảm Lq:", self.mp_lq_mh),
            ("Flux linkage:", self.mp_flux),
        ]
        for i, (label, widget) in enumerate(rows):
            gl.addWidget(QtWidgets.QLabel(label), i, 0)
            gl.addWidget(widget, i, 1)

        btn_row = QtWidgets.QHBoxLayout()
        rd_btn = QtWidgets.QPushButton("Đọc từ board")
        rd_btn.clicked.connect(self._read_motor_params)
        wr_btn = QtWidgets.QPushButton("Ghi xuống board")
        wr_btn.setObjectName("primaryBtn")
        wr_btn.clicked.connect(self._write_motor_params)
        btn_row.addWidget(rd_btn)
        btn_row.addWidget(wr_btn)
        gl.addLayout(btn_row, len(rows), 0, 1, 2)
        lay.addWidget(mg)

        # Self-commissioning
        cg = QtWidgets.QGroupBox("Self-Commissioning (giới hạn nguồn ~1 A khi test)")
        cl = QtWidgets.QVBoxLayout(cg)
        grid = QtWidgets.QGridLayout()
        b_rs = QtWidgets.QPushButton("1. Đo Rs")
        b_ld = QtWidgets.QPushButton("2. Đo Ld")
        b_lq = QtWidgets.QPushButton("3. Đo Lq")
        b_enc = QtWidgets.QPushButton("4. Calib Encoder 2 chiều (~9s)")
        b_rs.clicked.connect(lambda: self._start_comm_sequence(["rs"]))
        b_ld.clicked.connect(lambda: self._start_comm_sequence(["ld"]))
        b_lq.clicked.connect(lambda: self._start_comm_sequence(["lq"]))
        b_enc.clicked.connect(lambda: self._start_comm_sequence(["enc"]))
        grid.addWidget(b_rs, 0, 0); grid.addWidget(b_ld, 0, 1)
        grid.addWidget(b_lq, 1, 0); grid.addWidget(b_enc, 1, 1)
        cl.addLayout(grid)

        self.comm_all_btn = QtWidgets.QPushButton("▶  Chạy toàn bộ (Rs → Ld → Lq → PID → Encoder)")
        self.comm_all_btn.setObjectName("primaryBtn")
        self.comm_all_btn.setMinimumHeight(34)
        self.comm_all_btn.clicked.connect(lambda: self._start_comm_sequence(["rs", "ld", "lq", "bw", "enc"]))
        cl.addWidget(self.comm_all_btn)

        self.comm_prog = QtWidgets.QProgressBar()
        self.comm_prog.setValue(0)
        cl.addWidget(self.comm_prog)

        self.comm_status = QtWidgets.QLabel("Sẵn sàng.")
        self.comm_status.setWordWrap(True)
        self.comm_status.setStyleSheet("color:#94a3b8; font-size:11px;")
        cl.addWidget(self.comm_status)
        lay.addWidget(cg)

        # Flash & System
        fg = QtWidgets.QGroupBox("Lưu trữ Flash / Hệ thống")
        fl = QtWidgets.QHBoxLayout(fg)
        save_btn = QtWidgets.QPushButton("Lưu Flash")
        save_btn.setObjectName("primaryBtn")
        save_btn.clicked.connect(self._save_flash)
        def_btn = QtWidgets.QPushButton("Mặc định")
        def_btn.clicked.connect(self._default_config)
        rst_btn = QtWidgets.QPushButton("Reset MCU")
        rst_btn.clicked.connect(self._reset_mcu)
        fl.addWidget(save_btn); fl.addWidget(def_btn); fl.addWidget(rst_btn)
        lay.addWidget(fg)
        lay.addStretch()
        return w

    def _build_pid_tab(self):
        w = QtWidgets.QWidget()
        lay = QtWidgets.QVBoxLayout(w)
        lay.setSpacing(8)

        self.pid_widgets = {}

        def add_group(title, items):
            g = QtWidgets.QGroupBox(title)
            gl = QtWidgets.QGridLayout(g)
            for row, (reg, label, lo, hi, step, dec) in enumerate(items):
                sp = make_spin(lo, hi, step, dec)
                self.pid_widgets[reg] = sp
                gl.addWidget(QtWidgets.QLabel(label), row, 0)
                gl.addWidget(sp, row, 1)
            lay.addWidget(g)
            return g

        cg = add_group("Vòng dòng (Current Id / Iq)", [
            ("id_kp", "Id Kp:", 0.0, 200.0, 0.05, 5),
            ("id_ki", "Id Ki:", 0.0, 50000.0, 1.0, 2),
            ("iq_kp", "Iq Kp:", 0.0, 200.0, 0.05, 5),
            ("iq_ki", "Iq Ki:", 0.0, 50000.0, 1.0, 2),
        ])
        bw_row = QtWidgets.QHBoxLayout()
        bw_row.addWidget(QtWidgets.QLabel("Auto BW (Hz):"))
        self.bw_spin = make_spin(20.0, 2000.0, 25.0, 0, "Hz", 150.0)
        bw_row.addWidget(self.bw_spin)
        bw_btn = QtWidgets.QPushButton("Tính && Áp dụng")
        bw_btn.clicked.connect(self._apply_foc_bandwidth)
        bw_row.addWidget(bw_btn)
        cg.layout().addLayout(bw_row, 4, 0, 1, 2)

        add_group("Vòng tốc độ (Speed)", [
            ("speed_kp", "Speed Kp:", 0.0, 100.0, 0.001, 5),
            ("speed_ki", "Speed Ki:", 0.0, 500.0, 0.01, 4),
            ("speed_out_max", "Out Max (A):", 0.0, 30.0, 0.1, 2),
            ("speed_deadband", "Deadband:", 0.0, 50.0, 0.01, 3),
        ])

        add_group("Vòng vị trí (Position)", [
            ("position_kp", "Position Kp:", 0.0, 500.0, 0.1, 4),
            ("position_ki", "Position Ki:", 0.0, 500.0, 0.01, 4),
            ("position_kd", "Position Kd:", 0.0, 100.0, 0.01, 4),
            ("position_out_max", "Out Max (RPM):", 0.0, 10000.0, 10.0, 1),
            ("position_deadband", "Deadband (°):", 0.0, 20.0, 0.01, 3),
            ("position_d_filter_fc", "D-filter fc (Hz):", 1.0, 500.0, 5.0, 1),
        ])

        add_group("Impedance Control", [
            ("impedance_stiffness", "Stiffness (Kp):", 0.0, 50.0, 0.005, 5),
            ("impedance_damping", "Damping (Kd):", 0.0, 5.0, 0.001, 5),
        ])

        pr_row = QtWidgets.QHBoxLayout()
        preset_btn = QtWidgets.QPushButton("Preset êm PM6010 (150 Hz)")
        preset_btn.clicked.connect(self._apply_pm6010_quiet_preset)
        strong_btn = QtWidgets.QPushButton("Preset khỏe PM6010 (2.5 A + cứng trục)")
        strong_btn.clicked.connect(self._apply_pm6010_strong_preset)
        pr_row.addWidget(preset_btn)
        pr_row.addWidget(strong_btn)
        lay.addLayout(pr_row)

        br = QtWidgets.QHBoxLayout()
        rb = QtWidgets.QPushButton("Đọc tất cả PID")
        rb.clicked.connect(self._read_pid)
        wb = QtWidgets.QPushButton("Ghi tất cả PID")
        wb.setObjectName("primaryBtn")
        wb.clicked.connect(self._write_pid)
        br.addWidget(rb)
        br.addWidget(wb)
        lay.addLayout(br)
        lay.addStretch()
        return w

    def _build_console_tab(self):
        w = QtWidgets.QWidget()
        lay = QtWidgets.QVBoxLayout(w)
        lay.setSpacing(6)
        self.log_view = QtWidgets.QPlainTextEdit()
        self.log_view.setReadOnly(True)
        self.log_view.setMaximumBlockCount(1000)
        self.log_view.setStyleSheet('font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace; font-size: 11px;')
        lay.addWidget(self.log_view, 1)

        self.cmd_input = QtWidgets.QLineEdit()
        self.cmd_input.setPlaceholderText("Lệnh Python: vd motor.get_v_bus()  |  motor.get_rs()")
        self.cmd_input.returnPressed.connect(self._exec_console)
        lay.addWidget(self.cmd_input)
        return w

    # ---------------------------------------------------------- Logging/UI
    def _log(self, msg):
        ts = time.strftime("%H:%M:%S")
        self.log_view.appendPlainText(f"[{ts}] {msg}")
        self.status_lbl.setText(msg)

    def _refresh_ports(self):
        prev = self.port_combo.currentData()
        self.port_combo.clear()
        ports = [
            p for p in serial.tools.list_ports.comports()
            if p.vid is not None or not p.device.startswith("/dev/ttyS")
        ]
        # Prefer STM32 Virtual COM Port (0483:5740) over ST-LINK (0483:3752).
        ports.sort(key=lambda p: (0 if (p.vid == 0x0483 and p.pid == 0x5740) else 1, p.device))
        for p in ports:
            desc = p.description or "Serial"
            tag = " [foc_v2 CDC]" if (p.vid == 0x0483 and p.pid == 0x5740) else (" [ST-LINK]" if p.pid == 0x3752 else "")
            self.port_combo.addItem(f"{p.device} — {desc}{tag}", p.device)
        if prev:
            idx = self.port_combo.findData(prev)
            if idx >= 0:
                self.port_combo.setCurrentIndex(idx)

    def _toggle_connect(self):
        if self.client.connected:
            self._disconnect()
            return
        port = self.port_combo.currentData()
        if not port:
            self._log("Không tìm thấy cổng serial nào.")
            return
        baud = int(self.baud_combo.currentText())
        node = self.node_spin.value()
        try:
            self.client.connect(port, baud, node, self._on_stream_sample, self._on_conn_lost)
            ver = self.client.get_version()
            self.fw_label.setText(f"FW: {ver[0]}.{ver[1]}.{ver[2]}")
            self.connect_btn.setText("Ngắt kết nối")
            self.port_combo.setEnabled(False)
            self.node_spin.setEnabled(False)
            self._log(f"Đã kết nối {port} (node={node}, FW={ver[0]}.{ver[1]}.{ver[2]})")
            self._read_all_on_connect()
            self.stream_t0 = time.monotonic()
            # Sync any pre-selected channels, then apply default stream preset.
            self._clear_streams()
            self._apply_stream_preset(["rpm_ref", "actual_rpm", "iq"])
        except Exception as exc:
            self.client.disconnect()
            self._log(f"Lỗi kết nối {port}: {exc}")
            QtWidgets.QMessageBox.critical(self, "Lỗi kết nối", str(exc))

    def _disconnect(self):
        self.comm_timer.stop()
        self.comm_state = None
        self.client.disconnect()
        self.connect_btn.setText("Kết nối")
        self.port_combo.setEnabled(True)
        self.node_spin.setEnabled(True)
        self.fw_label.setText("FW: —")
        self._log("Đã ngắt kết nối.")

    def _on_conn_lost(self, err):
        self._disconnect()
        self._log(f"Mất kết nối serial: {err}")

    def _read_all_on_connect(self):
        try:
            mode = self.client.read("motor_mode")
            foc_mode = self.client.read("foc_mode")
            idx = self.foc_combo.findData(foc_mode)
            if idx >= 0:
                self.foc_combo.setCurrentIndex(idx)
            self._sync_mode_ui(mode)
            self._read_motor_params()
            self._read_pid()
        except Exception as exc:
            self._log(f"Không đọc hết tham số lúc kết nối: {exc}")

    # ------------------------------------------------------------- Control
    def emergency_stop(self):
        if not self.client.connected:
            return
        self.comm_timer.stop()
        self.comm_state = None
        try:
            self.client.write("motor_mode", MODE_DISABLE)
            self._sync_mode_ui(MODE_DISABLE)
            self._log("STOP! Đã chuyển motor về DISABLE (6).")
        except Exception as exc:
            self._log(f"Lỗi gửi STOP: {exc}")

    def _safe_write(self, name, value=None):
        if not self.client.connected:
            self._log("Chưa kết nối board.")
            return False
        try:
            self.client.write(name, value)
            self._log(f"Ghi {name} = {value}")
            return True
        except Exception as exc:
            self._log(f"Lỗi ghi {name}: {exc}")
            return False

    def _reset_angle_ui_cache(self):
        self.latest_values["actual_angle"] = 0.0
        self.latest_values["pos_ref"] = 0.0
        self.pill_angle.set_value("0.0°")
        for ch in self.active_streams.values():
            if ch["name"] in ("actual_angle", "pos_ref", "position_set_point"):
                ch["ema"] = None

    def _zero_angle(self):
        if not self.client.connected:
            self._log("Chưa kết nối board.")
            return
        try:
            self.client.write("zero_angle", None)
            self._reset_angle_ui_cache()
            if self.current_mode in (MODE_POSITION, MODE_IMPEDANCE):
                self._updating_slider = True
                self.sp_spin.setValue(0.0)
                self.sp_slider.setValue(0)
                self._updating_slider = False
            self._log("Đã xóa góc hiện tại về 0.0°.")
        except Exception as exc:
            self._log(f"Lỗi xóa góc: {exc}")

    def _set_mode(self, mode):
        if self._updating_mode_ui:
            return
        if not self.client.connected:
            self._sync_mode_ui(self.current_mode)
            self._log("Chưa kết nối board.")
            return
        try:
            prev_mode = self.current_mode
            self.client.write("motor_mode", mode)
            if mode in (MODE_POSITION, MODE_IMPEDANCE) and prev_mode != mode:
                self._reset_angle_ui_cache()
            self._sync_mode_ui(mode)
            self._log(f"Chế độ → {MODE_NAMES.get(mode, mode)}" + (" (đã tự xóa góc = 0°)" if mode in (MODE_POSITION, MODE_IMPEDANCE) and prev_mode != mode else ""))
        except Exception as exc:
            self._log(f"Lỗi đổi chế độ: {exc}")
            self._sync_mode_ui(self.current_mode)

    def _sync_mode_ui(self, mode):
        self.current_mode = mode
        self._updating_mode_ui = True
        btn = self.mode_buttons.get(mode)
        if btn:
            btn.setChecked(True)
        self._updating_mode_ui = False
        color = "#94a3b8" if mode == MODE_DISABLE else ("#f59e0b" if mode == MODE_VOLTAGE else "#22c55e")
        self.pill_mode.set_value(MODE_NAMES.get(mode, str(mode)), color)
        self._update_setpoint_ui(mode)

    def _speed_slider_limit(self):
        vbus = float(self.latest_values.get("v_bus", 0.0))
        kv = float(self.mp_kv.value())
        if vbus > 4.0 and kv > 0.1:
            return max(50, int(vbus * kv * 0.96))
        return 600

    def _max_no_load_rpm_hint(self):
        vbus = float(self.latest_values.get("v_bus", 0.0))
        kv = float(self.mp_kv.value())
        if vbus > 4.0 and kv > 0.1:
            return f" — Trần áp @ {vbus:.1f}V ≈ {vbus * kv * 0.98:.0f} RPM"
        return ""

    def _update_setpoint_ui(self, mode):
        # Clear quick preset buttons
        while self.quick_row.count():
            item = self.quick_row.takeAt(0)
            if item.widget():
                item.widget().deleteLater()

        self.vd_row_widget.setVisible(mode == MODE_VOLTAGE)
        self._updating_slider = True
        if mode == MODE_TORQUE:
            lim = max(0.5, self.mp_limit_i.value())
            self.sp_label.setText(f"Torque / Dòng Is_ref (±{lim:.1f} A)")
            self.sp_spin.setRange(-lim, lim); self.sp_spin.setSingleStep(0.05); self.sp_spin.setDecimals(2); self.sp_spin.setSuffix(" A")
            self._slider_scale = 100.0
            self.sp_slider.setRange(int(-lim * 100), int(lim * 100))
            presets = [-1.0, -0.3, 0.0, 0.3, 1.0]
            self._sp_reg = "current_set_point"
        elif mode == MODE_SPEED:
            slim = self._speed_slider_limit()
            self.sp_label.setText(f"Tốc độ rpm_ref (RPM){self._max_no_load_rpm_hint()}")
            self.sp_spin.setRange(-1500, 1500); self.sp_spin.setSingleStep(10); self.sp_spin.setDecimals(1); self.sp_spin.setSuffix(" RPM")
            self._slider_scale = 1.0
            self.sp_slider.setRange(-slim, slim)
            presets = [-200, -100, 0, 100, 200]
            self._sp_reg = "speed_set_point"
        elif mode in (MODE_POSITION, MODE_IMPEDANCE):
            self.sp_label.setText("Vị trí pos_ref (độ)")
            self.sp_spin.setRange(-3600, 3600); self.sp_spin.setSingleStep(15); self.sp_spin.setDecimals(1); self.sp_spin.setSuffix(" °")
            self._slider_scale = 1.0
            self.sp_slider.setRange(-360, 360)
            presets = [-180, -90, 0, 90, 180]
            self._sp_reg = "position_set_point" if mode == MODE_POSITION else "pos_ref"
        elif mode == MODE_VOLTAGE:
            self.sp_label.setText("Điện áp Open-loop Vq (V)")
            self.sp_spin.setRange(-6.0, 6.0); self.sp_spin.setSingleStep(0.1); self.sp_spin.setDecimals(2); self.sp_spin.setSuffix(" V")
            self._slider_scale = 100.0
            self.sp_slider.setRange(-600, 600)
            presets = [-2.0, -1.0, 0.0, 1.0, 2.0]
            self._sp_reg = "vq"
        else:
            self.sp_label.setText("Chế độ DISABLE — MOSFET đang tắt (an toàn)")
            self.sp_spin.setRange(-100, 100); self.sp_spin.setSuffix("")
            self._slider_scale = 1.0
            self.sp_slider.setRange(-100, 100)
            presets = []
            self._sp_reg = None

        enabled = self._sp_reg is not None
        self.sp_spin.setEnabled(enabled)
        self.sp_slider.setEnabled(enabled)
        self.sp_spin.setValue(0.0)
        self.sp_slider.setValue(0)
        for v in presets:
            b = QtWidgets.QPushButton(f"{v:g}")
            b.clicked.connect(lambda _=False, val=float(v): self._apply_quick_sp(val))
            self.quick_row.addWidget(b)
        self._updating_slider = False

    def _on_sp_spin_changed(self, val):
        if self._updating_slider:
            return
        self._updating_slider = True
        self.sp_slider.setValue(int(round(val * self._slider_scale)))
        self._updating_slider = False

    def _on_sp_slider_changed(self, sval):
        if self._updating_slider:
            return
        self._updating_slider = True
        self.sp_spin.setValue(sval / self._slider_scale)
        self._updating_slider = False
        if self.live_send_cb.isChecked() and self._sp_reg and self.client.connected:
            self._slider_pending = True

    def _flush_slider(self):
        if self._slider_pending and self._sp_reg and self.client.connected:
            self._slider_pending = False
            try:
                self.client.write(self._sp_reg, float(self.sp_spin.value()))
            except Exception as exc:
                self._log(f"Lỗi gửi setpoint: {exc}")

    def _send_setpoint_now(self):
        if self._sp_reg and self.client.connected:
            self._safe_write(self._sp_reg, float(self.sp_spin.value()))

    def _apply_quick_sp(self, val):
        self.sp_spin.setValue(val)
        self._send_setpoint_now()

    def _run_s_curve(self):
        if not self.client.connected:
            return
        try:
            self.client.write("trajectory_v_max", self.sc_vmax.value())
            self.client.write("trajectory_a_max", self.sc_amax.value())
            self.client.write("trajectory_j_max", self.sc_jmax.value())
            self.client.write("motor_mode", MODE_POSITION)
            self._sync_mode_ui(MODE_POSITION)
            self.client.write("trajectory_target_pos", self.sc_target.value())
            self._log(f"S-Curve → {self.sc_target.value():.1f}°")
        except Exception as exc:
            self._log(f"Lỗi S-Curve: {exc}")

    # --------------------------------------------------------------- Setup
    def _read_motor_params(self):
        if not self.client.connected:
            return
        try:
            self.mp_poles.setValue(self.client.read("pole_pairs"))
            self.mp_limit_i.setValue(self.client.read("limit_current"))
            self.mp_kv.setValue(self.client.read("kv"))
            self.mp_gear.setValue(self.client.read("gear_ratio"))
            self.mp_rs.setValue(self.client.read("rs"))
            self.mp_ld_mh.setValue(self.client.read("ld") * 1000.0)
            self.mp_lq_mh.setValue(self.client.read("lq") * 1000.0)
            self.mp_flux.setValue(self.client.read("flux_linkage"))
            self._log("Đã đọc thông số động cơ.")
        except Exception as exc:
            self._log(f"Lỗi đọc thông số động cơ: {exc}")

    def _write_motor_params(self):
        if not self.client.connected:
            return
        try:
            lim_i = float(self.mp_limit_i.value())
            self.client.write("pole_pairs", int(self.mp_poles.value()))
            self.client.write("limit_current", lim_i)
            # Keep speed loop current ceiling synced so Speed/Position modes aren't stuck at old 1.3 A.
            self.client.write("speed_out_max", lim_i)
            if "speed_out_max" in self.pid_widgets:
                self.pid_widgets["speed_out_max"].setValue(lim_i)
            self.client.write("kv", float(self.mp_kv.value()))
            self.client.write("gear_ratio", float(self.mp_gear.value()))
            self.client.write("rs", float(self.mp_rs.value()))
            self.client.write("ld", float(self.mp_ld_mh.value()) / 1000.0)
            self.client.write("lq", float(self.mp_lq_mh.value()) / 1000.0)
            self.client.write("flux_linkage", float(self.mp_flux.value()))
            self._log(f"Đã ghi thông số động cơ (limit_current = speed_out_max = {lim_i:.2f} A).")
            if self.current_mode == MODE_TORQUE:
                self._update_setpoint_ui(MODE_TORQUE)
        except Exception as exc:
            self._log(f"Lỗi ghi thông số động cơ: {exc}")

    def _read_pid(self):
        if not self.client.connected:
            return
        try:
            for reg, sp in self.pid_widgets.items():
                sp.setValue(float(self.client.read(reg)))
            self._log("Đã đọc toàn bộ PID.")
        except Exception as exc:
            self._log(f"Lỗi đọc PID: {exc}")

    def _write_pid(self):
        if not self.client.connected:
            return
        try:
            for reg, sp in self.pid_widgets.items():
                self.client.write(reg, float(sp.value()))
            self._log("Đã ghi toàn bộ PID.")
        except Exception as exc:
            self._log(f"Lỗi ghi PID: {exc}")

    def _apply_foc_bandwidth(self):
        if not self.client.connected:
            return
        try:
            rs = self.client.read("rs") / 2.0
            ld = self.client.read("ld") / 2.0
            lq = self.client.read("lq") / 2.0
            if rs <= 0 or ld <= 0 or lq <= 0:
                self._log("Rs/Ld/Lq = 0 — hãy đo Rs, Ld, Lq trước khi tính PID.")
                return
            w = 2.0 * math.pi * self.bw_spin.value()
            id_kp, id_ki = ld * w, rs * w
            iq_kp, iq_ki = lq * w, rs * w
            for reg, val in (("id_kp", id_kp), ("id_ki", id_ki), ("id_deadband", 0.0),
                             ("iq_kp", iq_kp), ("iq_ki", iq_ki), ("iq_deadband", 0.0)):
                self.client.write(reg, float(val))
            self.pid_widgets["id_kp"].setValue(id_kp)
            self.pid_widgets["id_ki"].setValue(id_ki)
            self.pid_widgets["iq_kp"].setValue(iq_kp)
            self.pid_widgets["iq_ki"].setValue(iq_ki)
            self._log(f"PID dòng BW={self.bw_spin.value():.0f} Hz: Kp_d={id_kp:.4f}, Kp_q={iq_kp:.4f}, Ki={id_ki:.1f}")
        except Exception as exc:
            self._log(f"Lỗi tính PID dòng: {exc}")

    def _apply_pm6010_quiet_preset(self):
        if not self.client.connected:
            self._log("Chưa kết nối board.")
            return
        self.bw_spin.setValue(150.0)
        self._apply_foc_bandwidth()
        quiet = {
            "speed_kp": 0.0075,
            "speed_ki": 0.30,
            "speed_out_max": min(2.6, max(0.5, self.mp_limit_i.value())),
            "speed_deadband": 0.0,
            "position_kp": 4.0,
            "position_ki": 0.0,
            "position_kd": 0.03,
            "position_out_max": 300.0,
            "position_deadband": 0.0,
            "position_d_filter_fc": 25.0,
        }
        try:
            for reg, val in quiet.items():
                self.client.write(reg, float(val))
                if reg in self.pid_widgets:
                    self.pid_widgets[reg].setValue(val)
            self._log("Đã áp dụng preset êm PM6010 (nhớ bấm Lưu Flash ở tab Cài đặt).")
        except Exception as exc:
            self._log(f"Lỗi áp dụng preset PM6010: {exc}")

    def _apply_pm6010_strong_preset(self):
        if not self.client.connected:
            self._log("Chưa kết nối board.")
            return
        # foc_v2 R015 + 40 V/V CSA linear ceiling is +-2.75 A; 2.50 A gives ~2x torque safely.
        lim_i = 2.50
        self.mp_limit_i.setValue(lim_i)
        self.bw_spin.setValue(220.0)
        self._apply_foc_bandwidth()
        strong = {
            "limit_current": lim_i,
            "speed_kp": 0.0095,
            "speed_ki": 0.75,
            "speed_out_max": lim_i,
            "speed_deadband": 0.0,
            "position_kp": 10.0,
            "position_ki": 0.0,
            "position_kd": 0.05,
            "position_out_max": 360.0,
            "position_deadband": 0.0,
            "position_d_filter_fc": 30.0,
            "impedance_stiffness": 0.15,
            "impedance_damping": 0.003,
        }
        try:
            for reg, val in strong.items():
                self.client.write(reg, float(val))
                if reg in self.pid_widgets:
                    self.pid_widgets[reg].setValue(val)
            self._log("Đã áp dụng Preset khỏe PM6010 (2.50 A — mô-men ~2x, cứng trục hơn; nhớ Lưu Flash).")
        except Exception as exc:
            self._log(f"Lỗi áp dụng preset khỏe PM6010: {exc}")

    def _start_comm_sequence(self, steps):
        if not self.client.connected:
            self._log("Chưa kết nối board.")
            return
        if self.comm_state is not None:
            self._log("Self-commissioning đang chạy.")
            return
        if "enc" in steps:
            ok = QtWidgets.QMessageBox.question(
                self,
                "Xác nhận Calib Encoder",
                "Motor sẽ tự quay 1 vòng cơ khí (~6 giây) để calib encoder.\n"
                "Đảm bảo trục motor tự do và đã giới hạn dòng nguồn thấp (~1 A).\n\nTiếp tục?",
            )
            if ok != QtWidgets.QMessageBox.Yes:
                return
        self.comm_state = {
            "steps": list(steps),
            "idx": 0,
            "active": False,
            "t0": 0.0,
            "timeout": 12.0,
        }
        self.comm_prog.setValue(0)
        self.comm_all_btn.setEnabled(False)
        self.comm_timer.start()
        self._comm_tick()

    def _comm_tick(self):
        st = self.comm_state
        if st is None:
            self.comm_timer.stop()
            return
        steps = st["steps"]
        if st["idx"] >= len(steps):
            self.comm_timer.stop()
            self.comm_state = None
            self.comm_all_btn.setEnabled(True)
            self.comm_prog.setValue(100)
            self._read_motor_params()
            self._sync_mode_ui(MODE_DISABLE)
            self.comm_status.setText("Hoàn tất! Nhấn 'Lưu Flash' nếu kết quả ổn định.")
            self._log("Hoàn tất self-commissioning.")
            return

        step = steps[st["idx"]]
        if step == "bw":
            self.comm_status.setText("Đang tính PID dòng theo Rs/Ld/Lq...")
            self._apply_foc_bandwidth()
            st["idx"] += 1
            self.comm_prog.setValue(int(st["idx"] * 100 / len(steps)))
            return

        cmd_map = {
            "rs": ("start_measure_resistance", "Đang đo điện trở pha Rs...", 3.0),
            "ld": ("start_measure_ld", "Đang đo điện cảm Ld...", 3.0),
            "lq": ("start_measure_lq", "Đang đo điện cảm Lq...", 3.0),
            "enc": ("start_calibrate_abs_encoder", "Đang quay calib encoder 2 chiều (~9s)...", 18.0),
        }
        reg, label, timeout = cmd_map[step]

        try:
            if not st["active"]:
                self.comm_status.setText(label)
                self._log(label)
                self.client.write(reg, None)
                st["active"] = True
                st["t0"] = time.monotonic()
                st["timeout"] = timeout
                return

            elapsed = time.monotonic() - st["t0"]
            mode = self.client.read("motor_mode", timeout=1.5)
            if elapsed >= 0.35 and mode == MODE_DISABLE:
                if step == "rs":
                    self._log(f"Rs = {self.client.read('rs'):.4f} Ω")
                elif step == "ld":
                    self._log(f"Ld = {self.client.read('ld') * 1000.0:.4f} mH")
                elif step == "lq":
                    self._log(f"Lq = {self.client.read('lq') * 1000.0:.4f} mH")
                elif step == "enc":
                    self._log("Calib encoder xong.")
                st["idx"] += 1
                st["active"] = False
                self.comm_prog.setValue(int(st["idx"] * 100 / len(steps)))
            elif elapsed > st["timeout"]:
                raise TimeoutError(f"Quá thời gian ở bước {step}")
        except Exception as exc:
            self.comm_timer.stop()
            self.comm_state = None
            self.comm_all_btn.setEnabled(True)
            self.comm_status.setText(f"Lỗi: {exc}")
            self._log(f"Lỗi self-commissioning ({step}): {exc}")

    def _save_flash(self):
        if not self.client.connected:
            self._log("Chưa kết nối board.")
            return
        self._log("Đang lưu Flash Sector 11 (~1–2s), tạm tắt motor...")
        QtWidgets.QApplication.processEvents()
        try:
            self.client.write("save_config", None, timeout=5.0)
            self._sync_mode_ui(MODE_DISABLE)
            self._log("Đã lưu cấu hình vào Flash (Sector 11) thành công.")
        except Exception as exc:
            self._log(f"Lỗi lưu Flash: {exc}")

    def _default_config(self):
        ok = QtWidgets.QMessageBox.question(self, "Khôi phục mặc định", "Đưa toàn bộ cấu hình trên RAM về mặc định?")
        if ok == QtWidgets.QMessageBox.Yes and self._safe_write("default_config", None):
            self._read_all_on_connect()

    def _reset_mcu(self):
        ok = QtWidgets.QMessageBox.question(self, "Reset MCU", "Khởi động lại STM32F405 ngay bây giờ?")
        if ok == QtWidgets.QMessageBox.Yes:
            self._safe_write("system_reset", None)
            self._disconnect()

    # ------------------------------------------------------------ Streaming
    def _toggle_channel_drawer(self, shown):
        self.channel_drawer.setVisible(shown)
        self.drawer_btn.setText("Chọn kênh ▴" if shown else "Chọn kênh ▾")

    def _apply_stream_preset(self, names):
        wanted = set(names)
        # Disable removed channels first to avoid transiently hitting MAX_STREAM_CHANNELS.
        for name, cb in self.channel_checks.items():
            if name not in wanted and cb.isChecked():
                cb.setChecked(False)
        for name, cb in self.channel_checks.items():
            if name in wanted and not cb.isChecked():
                cb.setChecked(True)

    def _clear_streams(self):
        for cb in self.channel_checks.values():
            if cb.isChecked():
                cb.setChecked(False)

    def _on_channel_toggled(self, name, checked, widget):
        reg = self.client.regs_by_name[name]
        addr = reg["address"]
        if checked:
            if len(self.active_streams) >= MAX_STREAM_CHANNELS and addr not in self.active_streams:
                widget.blockSignals(True)
                widget.setChecked(False)
                widget.blockSignals(False)
                self._log(f"Tối đa {MAX_STREAM_CHANNELS} kênh streaming.")
                return
            if self.client.connected:
                try:
                    self.client.set_streaming(name, True)
                except Exception as exc:
                    self._log(f"Không bật stream {name}: {exc}")
            used = {c["color"] for c in self.active_streams.values()}
            color = next((c for c in CHANNEL_COLORS if c not in used), CHANNEL_COLORS[0])
            curve = self.plot.plot(pen=pg.mkPen(color=color, width=2), name=name)
            lbl = QtWidgets.QLabel(f"{name}: —")
            lbl.setStyleSheet(f"color:{color}; font-weight:700; font-family:monospace;")
            self.readout_bar.insertWidget(self.readout_bar.count() - 1, lbl)
            self.active_streams[addr] = {
                "name": name,
                "color": color,
                "curve": curve,
                "label": lbl,
                "ema": None,
                "x": deque(maxlen=self.max_points),
                "y": deque(maxlen=self.max_points),
            }
        else:
            if self.client.connected:
                try:
                    self.client.set_streaming(name, False)
                except Exception:
                    pass
            ch = self.active_streams.pop(addr, None)
            if ch:
                self.plot.removeItem(ch["curve"])
                self.legend.removeItem(ch["name"])
                self.readout_bar.removeWidget(ch["label"])
                ch["label"].deleteLater()
        self.stream_count_lbl.setText(f"Stream: {len(self.active_streams)}/{MAX_STREAM_CHANNELS}")

    def _on_stream_sample(self, addr, value):
        if self.paused:
            return
        ch = self.active_streams.get(addr)
        if not ch:
            return
        self.stream_counter += 1
        alpha = float(self.smooth_combo.currentData() or 1.0)
        if alpha < 0.999 and ch["ema"] is not None:
            disp = ch["ema"] + alpha * (value - ch["ema"])
        else:
            disp = value
        ch["ema"] = disp
        ch["x"].append(time.monotonic() - self.stream_t0)
        ch["y"].append(disp)
        self.latest_values[ch["name"]] = disp
        self.fps_count += 1

    def _redraw_plot(self):
        if not self.active_streams or self.paused:
            return
        y_min, y_max = None, None
        for ch in self.active_streams.values():
            if not ch["y"]:
                continue
            ys = np.fromiter(ch["y"], dtype=float)
            xs = np.fromiter(ch["x"], dtype=float)
            ch["curve"].setData(xs, ys)
            ch["label"].setText(f"{ch['name']}: {ys[-1]:.3f}")
            cmin, cmax = float(np.min(ys)), float(np.max(ys))
            y_min = cmin if y_min is None else min(y_min, cmin)
            y_max = cmax if y_max is None else max(y_max, cmax)

        if self.auto_range_cb.isChecked() and y_min is not None:
            pad = max(1.0, (y_max - y_min) * 0.15)
            self.plot.setYRange(y_min - pad, y_max + pad, padding=0)

        self._refresh_header_pills()

    def _refresh_header_pills(self):
        lv = self.latest_values
        if "v_bus" in lv:
            self.pill_vbus.set_value(f"{lv['v_bus']:.2f} V", "#38bdf8")
            if self.current_mode == MODE_SPEED:
                self.sp_label.setText(f"Tốc độ rpm_ref (RPM){self._max_no_load_rpm_hint()}")
                slim = self._speed_slider_limit()
                if self.sp_slider.maximum() != slim and not self.sp_slider.isSliderDown():
                    self._updating_slider = True
                    self.sp_slider.setRange(-slim, slim)
                    self.sp_slider.setValue(max(-slim, min(slim, int(round(self.sp_spin.value())))))
                    self._updating_slider = False
        if "actual_rpm" in lv:
            self.pill_rpm.set_value(f"{lv['actual_rpm']:.1f}")
        if "actual_angle" in lv:
            self.pill_angle.set_value(f"{lv['actual_angle']:.1f}°")
        if "iq" in lv:
            self.pill_iq.set_value(f"{lv['iq']:.2f} A")
        if "id" in lv:
            self.pill_id.set_value(f"{lv['id']:.2f} A")

    def _poll_status(self):
        if not self.client.connected or self.comm_state is not None:
            return
        streaming_names = {c["name"] for c in self.active_streams.values()}
        try:
            mode = self.client.read("motor_mode")
            if mode != self.current_mode:
                self._sync_mode_ui(mode)
            for name in ("v_bus", "actual_rpm", "actual_angle", "iq", "id"):
                if name not in streaming_names:
                    self.latest_values[name] = self.client.read(name)
            self._refresh_header_pills()
        except Exception:
            pass

    def _toggle_pause(self, paused):
        self.paused = paused
        self.pause_btn.setText("Tiếp tục" if paused else "Tạm dừng")

    def _clear_plot(self):
        for ch in self.active_streams.values():
            ch["x"].clear()
            ch["y"].clear()
            ch["ema"] = None
            ch["curve"].setData([], [])
        self.stream_counter = 0
        self.stream_t0 = time.monotonic()

    def _change_window(self, text):
        self.max_points = int(text)
        for ch in self.active_streams.values():
            ch["x"] = deque(ch["x"], maxlen=self.max_points)
            ch["y"] = deque(ch["y"], maxlen=self.max_points)

    def _update_fps(self):
        self.fps_val = self.fps_count
        self.fps_count = 0
        self.plot_info.setText(f"Samples: {self.stream_counter} | Rate: {self.fps_val} pt/s")

    def _export_csv(self):
        if not self.active_streams:
            self._log("Chưa có dữ liệu để xuất CSV.")
            return
        path, _ = QtWidgets.QFileDialog.getSaveFileName(self, "Lưu CSV", "sf_motion_log.csv", "CSV (*.csv)")
        if not path:
            return
        chs = list(self.active_streams.values())
        max_len = max(len(c["y"]) for c in chs)
        with open(path, "w", newline="", encoding="utf-8") as f:
            writer = csv.writer(f)
            writer.writerow(["sample"] + [c["name"] for c in chs])
            ys = [list(c["y"]) for c in chs]
            for i in range(max_len):
                row = [i] + [arr[i] if i < len(arr) else "" for arr in ys]
                writer.writerow(row)
        self._log(f"Đã xuất {max_len} dòng → {path}")

    # ------------------------------------------------------------- Console
    def _exec_console(self):
        cmd = self.cmd_input.text().strip()
        if not cmd:
            return
        self.cmd_input.clear()
        self.log_view.appendPlainText(f">>> {cmd}")
        buf = io.StringIO()
        try:
            with contextlib.redirect_stdout(buf):
                try:
                    res = eval(cmd, globals(), self.console_ns)
                    if res is not None:
                        print(res)
                except SyntaxError:
                    exec(cmd, globals(), self.console_ns)
            out = buf.getvalue().rstrip()
            if out:
                self.log_view.appendPlainText(out)
        except Exception:
            self.log_view.appendPlainText(traceback.format_exc().rstrip())

    def closeEvent(self, event):
        self._disconnect()
        event.accept()


def main():
    app = QtWidgets.QApplication(sys.argv)
    app.setStyle("Fusion")
    app.setStyleSheet(DARK_QSS)
    win = SFMotionApp()
    win.show()
    sys.exit(app.exec_())


if __name__ == "__main__":
    main()
