#!/usr/bin/env python3
"""
PyQt5 GUI controller for ESP32 UDP haptic interface.

Protocol:
  AMP,<motor|ALL>,<duty>
  PATTERN,<motor|ALL>,<id>
  HAPTIC,<motor|ALL>,<id>,<amp>
  STOP,<motor|ALL>
  FREQ,<hz>
  PING
"""

import argparse
import socket
import sys
import time
from datetime import datetime

from PyQt5 import QtCore, QtWidgets

DEFAULT_IP = "192.168.137.180"
DEFAULT_PORT = 5005
TIMEOUT_S = 1.5

PATTERNS = [
    (0, "CLICK"),
    (1, "DOUBLE_CLICK"),
    (2, "BUZZ"),
    (3, "RAMP_UP"),
    (4, "RAMP_DOWN"),
    (5, "HEARTBEAT"),
    (6, "SOS"),
    (7, "SINE_WAVE"),
    (8, "TICK"),
    (9, "ALERT"),
    (10, "CONFIRM"),
    (11, "LONG_BUZZ"),
]

MODE_FAMILIES = [
    "Transient: CLICK / DOUBLE_CLICK / TICK",
    "Burst train: ALERT / HEARTBEAT / SOS",
    "Sustained: BUZZ / LONG_BUZZ",
    "Envelope: RAMP_UP / RAMP_DOWN / CONFIRM",
    "Texture: SINE_WAVE (amplitude modulation)",
]

HF_BROAD_RANGE_HZ = (5, 300)
HF_RECOMMENDED_SWEEP_HZ = (120, 220)
HF_F0_HZ = 160


class UdpHapticClient:
    def __init__(self, ip: str, port: int, timeout_s: float = TIMEOUT_S) -> None:
        self.ip = ip
        self.port = port
        self.timeout_s = timeout_s

    def set_target(self, ip: str, port: int) -> None:
        self.ip = ip
        self.port = port

    def send(self, cmd: str) -> str:
        addr = (self.ip, self.port)
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.settimeout(self.timeout_s)
        try:
            sock.sendto(cmd.encode(), addr)
            data, _ = sock.recvfrom(256)
            return data.decode(errors="replace")
        except socket.timeout:
            return "(timeout)"
        except OSError as err:
            return f"(socket error: {err})"
        finally:
            sock.close()


class SweepWorker(QtCore.QObject):
    progress = QtCore.pyqtSignal(int, str)
    done = QtCore.pyqtSignal()

    def __init__(self, ip: str, port: int, start_hz: int, end_hz: int, step_hz: int, hold_s: float):
        super().__init__()
        self._client = UdpHapticClient(ip, port)
        self._start_hz = start_hz
        self._end_hz = end_hz
        self._step_hz = step_hz
        self._hold_s = hold_s
        self._stop = False

    @QtCore.pyqtSlot()
    def run(self) -> None:
        f = self._start_hz
        while f <= self._end_hz and not self._stop:
            resp = self._client.send(f"FREQ,{f}")
            self.progress.emit(f, resp)
            end_t = time.time() + self._hold_s
            while time.time() < end_t and not self._stop:
                time.sleep(0.05)
            f += self._step_hz
        self.done.emit()

    @QtCore.pyqtSlot()
    def stop(self) -> None:
        self._stop = True


class MainWindow(QtWidgets.QWidget):
    def __init__(self, ip: str, port: int) -> None:
        super().__init__()
        self.setWindowTitle("ESP32 Haptic Control (PyQt5)")
        self.resize(860, 620)

        self.client = UdpHapticClient(ip, port)
        self.sweep_thread = None
        self.sweep_worker = None

        self._build_ui(ip, port)

    def _build_ui(self, ip: str, port: int) -> None:
        main = QtWidgets.QVBoxLayout(self)

        target_group = QtWidgets.QGroupBox("Target")
        target_layout = QtWidgets.QGridLayout(target_group)
        self.ip_edit = QtWidgets.QLineEdit(ip)
        self.port_spin = QtWidgets.QSpinBox()
        self.port_spin.setRange(1, 65535)
        self.port_spin.setValue(port)
        ping_btn = QtWidgets.QPushButton("PING")
        ping_btn.clicked.connect(lambda: self._send_and_log("PING"))
        target_layout.addWidget(QtWidgets.QLabel("IP"), 0, 0)
        target_layout.addWidget(self.ip_edit, 0, 1)
        target_layout.addWidget(QtWidgets.QLabel("Port"), 0, 2)
        target_layout.addWidget(self.port_spin, 0, 3)
        target_layout.addWidget(ping_btn, 0, 4)
        main.addWidget(target_group)

        note_group = QtWidgets.QGroupBox("HF Notes (from motor.pdf)")
        note_layout = QtWidgets.QVBoxLayout(note_group)
        note_layout.addWidget(
            QtWidgets.QLabel(
                f"HF F0 = {HF_F0_HZ} Hz, broad response = {HF_BROAD_RANGE_HZ[0]}-{HF_BROAD_RANGE_HZ[1]} Hz, "
                f"recommended sweep = {HF_RECOMMENDED_SWEEP_HZ[0]}-{HF_RECOMMENDED_SWEEP_HZ[1]} Hz."
            )
        )
        for line in MODE_FAMILIES:
            note_layout.addWidget(QtWidgets.QLabel(f"- {line}"))
        main.addWidget(note_group)

        control_group = QtWidgets.QGroupBox("Command Control")
        control_layout = QtWidgets.QGridLayout(control_group)

        self.motor_combo = QtWidgets.QComboBox()
        self.motor_combo.addItems(["ALL", "1", "2", "3", "4"])

        self.amp_spin = QtWidgets.QSpinBox()
        self.amp_spin.setRange(0, 100)
        self.amp_spin.setValue(60)

        self.pattern_combo = QtWidgets.QComboBox()
        for pid, name in PATTERNS:
            self.pattern_combo.addItem(f"{pid}: {name}", pid)

        self.freq_spin = QtWidgets.QSpinBox()
        self.freq_spin.setRange(10, 1000)
        self.freq_spin.setValue(HF_F0_HZ)

        amp_btn = QtWidgets.QPushButton("Send AMP")
        amp_btn.clicked.connect(self._on_amp)
        pattern_btn = QtWidgets.QPushButton("Play PATTERN")
        pattern_btn.clicked.connect(self._on_pattern)
        haptic_btn = QtWidgets.QPushButton("Play HAPTIC (mode+amp)")
        haptic_btn.clicked.connect(self._on_haptic)
        stop_btn = QtWidgets.QPushButton("Stop Selected")
        stop_btn.clicked.connect(self._on_stop_selected)
        stop_all_btn = QtWidgets.QPushButton("Stop ALL")
        stop_all_btn.clicked.connect(lambda: self._send_and_log("STOP,ALL"))
        freq_btn = QtWidgets.QPushButton("Set FREQ")
        freq_btn.clicked.connect(self._on_freq)

        control_layout.addWidget(QtWidgets.QLabel("Motor"), 0, 0)
        control_layout.addWidget(self.motor_combo, 0, 1)
        control_layout.addWidget(QtWidgets.QLabel("Amplitude (%)"), 0, 2)
        control_layout.addWidget(self.amp_spin, 0, 3)
        control_layout.addWidget(amp_btn, 0, 4)

        control_layout.addWidget(QtWidgets.QLabel("Pattern"), 1, 0)
        control_layout.addWidget(self.pattern_combo, 1, 1, 1, 2)
        control_layout.addWidget(pattern_btn, 1, 3)
        control_layout.addWidget(haptic_btn, 1, 4)

        control_layout.addWidget(QtWidgets.QLabel("Frequency (Hz)"), 2, 0)
        control_layout.addWidget(self.freq_spin, 2, 1)
        control_layout.addWidget(freq_btn, 2, 2)
        control_layout.addWidget(stop_btn, 2, 3)
        control_layout.addWidget(stop_all_btn, 2, 4)

        main.addWidget(control_group)

        sweep_group = QtWidgets.QGroupBox("Frequency Sweep")
        sweep_layout = QtWidgets.QGridLayout(sweep_group)
        self.sweep_start = QtWidgets.QSpinBox()
        self.sweep_end = QtWidgets.QSpinBox()
        self.sweep_step = QtWidgets.QSpinBox()
        self.sweep_hold = QtWidgets.QDoubleSpinBox()
        for box in (self.sweep_start, self.sweep_end):
            box.setRange(10, 1000)
        self.sweep_step.setRange(1, 500)
        self.sweep_hold.setRange(0.1, 10.0)
        self.sweep_hold.setSingleStep(0.1)

        self.sweep_start.setValue(HF_RECOMMENDED_SWEEP_HZ[0])
        self.sweep_end.setValue(HF_RECOMMENDED_SWEEP_HZ[1])
        self.sweep_step.setValue(5)
        self.sweep_hold.setValue(0.6)

        self.sweep_start_btn = QtWidgets.QPushButton("Start Sweep")
        self.sweep_stop_btn = QtWidgets.QPushButton("Stop Sweep")
        self.sweep_stop_btn.setEnabled(False)
        self.sweep_start_btn.clicked.connect(self._start_sweep)
        self.sweep_stop_btn.clicked.connect(self._stop_sweep)

        sweep_layout.addWidget(QtWidgets.QLabel("Start"), 0, 0)
        sweep_layout.addWidget(self.sweep_start, 0, 1)
        sweep_layout.addWidget(QtWidgets.QLabel("End"), 0, 2)
        sweep_layout.addWidget(self.sweep_end, 0, 3)
        sweep_layout.addWidget(QtWidgets.QLabel("Step"), 0, 4)
        sweep_layout.addWidget(self.sweep_step, 0, 5)
        sweep_layout.addWidget(QtWidgets.QLabel("Hold (s)"), 0, 6)
        sweep_layout.addWidget(self.sweep_hold, 0, 7)
        sweep_layout.addWidget(self.sweep_start_btn, 0, 8)
        sweep_layout.addWidget(self.sweep_stop_btn, 0, 9)
        main.addWidget(sweep_group)

        log_group = QtWidgets.QGroupBox("Log")
        log_layout = QtWidgets.QVBoxLayout(log_group)
        self.log_text = QtWidgets.QPlainTextEdit()
        self.log_text.setReadOnly(True)
        log_layout.addWidget(self.log_text)
        main.addWidget(log_group, stretch=1)

    def _target(self):
        ip = self.ip_edit.text().strip()
        port = int(self.port_spin.value())
        self.client.set_target(ip, port)
        return ip, port

    def _log(self, msg: str) -> None:
        ts = datetime.now().strftime("%H:%M:%S")
        self.log_text.appendPlainText(f"[{ts}] {msg}")

    def _send_and_log(self, cmd: str) -> str:
        ip, port = self._target()
        resp = self.client.send(cmd)
        self._log(f"{ip}:{port} <- {cmd} -> {resp}")
        return resp

    def _motor_token(self) -> str:
        return self.motor_combo.currentText()

    def _pattern_id(self) -> int:
        return int(self.pattern_combo.currentData())

    def _on_amp(self) -> None:
        cmd = f"AMP,{self._motor_token()},{self.amp_spin.value()}"
        self._send_and_log(cmd)

    def _on_pattern(self) -> None:
        cmd = f"PATTERN,{self._motor_token()},{self._pattern_id()}"
        self._send_and_log(cmd)

    def _on_haptic(self) -> None:
        cmd = f"HAPTIC,{self._motor_token()},{self._pattern_id()},{self.amp_spin.value()}"
        self._send_and_log(cmd)

    def _on_stop_selected(self) -> None:
        token = self._motor_token()
        cmd = "STOP,ALL" if token == "ALL" else f"STOP,{token}"
        self._send_and_log(cmd)

    def _on_freq(self) -> None:
        cmd = f"FREQ,{self.freq_spin.value()}"
        self._send_and_log(cmd)

    def _start_sweep(self) -> None:
        start_hz = int(self.sweep_start.value())
        end_hz = int(self.sweep_end.value())
        step_hz = int(self.sweep_step.value())
        hold_s = float(self.sweep_hold.value())

        if end_hz < start_hz:
            QtWidgets.QMessageBox.warning(self, "Sweep Error", "End must be >= Start.")
            return
        if step_hz <= 0:
            QtWidgets.QMessageBox.warning(self, "Sweep Error", "Step must be > 0.")
            return

        ip, port = self._target()
        self._send_and_log("AMP,1,100")
        self._log(f"Sweep start: {start_hz}..{end_hz} Hz, step={step_hz}, hold={hold_s}s")

        self.sweep_thread = QtCore.QThread(self)
        self.sweep_worker = SweepWorker(ip, port, start_hz, end_hz, step_hz, hold_s)
        self.sweep_worker.moveToThread(self.sweep_thread)
        self.sweep_thread.started.connect(self.sweep_worker.run)
        self.sweep_worker.progress.connect(self._on_sweep_progress)
        self.sweep_worker.done.connect(self._on_sweep_done)
        self.sweep_worker.done.connect(self.sweep_thread.quit)
        self.sweep_worker.done.connect(self.sweep_worker.deleteLater)
        self.sweep_thread.finished.connect(self.sweep_thread.deleteLater)
        self.sweep_thread.start()

        self.sweep_start_btn.setEnabled(False)
        self.sweep_stop_btn.setEnabled(True)

    def _stop_sweep(self) -> None:
        if self.sweep_worker is not None:
            self.sweep_worker.stop()

    @QtCore.pyqtSlot(int, str)
    def _on_sweep_progress(self, freq_hz: int, resp: str) -> None:
        self._log(f"Sweep FREQ,{freq_hz} -> {resp}")

    @QtCore.pyqtSlot()
    def _on_sweep_done(self) -> None:
        self.sweep_start_btn.setEnabled(True)
        self.sweep_stop_btn.setEnabled(False)
        self._send_and_log(f"FREQ,{HF_F0_HZ}")
        self._log("Sweep done, restored to HF F0.")
        self.sweep_worker = None
        self.sweep_thread = None

    def closeEvent(self, event):  # noqa: N802
        if self.sweep_worker is not None:
            self.sweep_worker.stop()
        if self.sweep_thread is not None:
            self.sweep_thread.quit()
            self.sweep_thread.wait(1000)
        super().closeEvent(event)


def main() -> None:
    parser = argparse.ArgumentParser(description="PyQt5 GUI for ESP32 UDP haptic control")
    parser.add_argument("--ip", default=DEFAULT_IP, help=f"ESP32 IP (default: {DEFAULT_IP})")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help=f"UDP port (default: {DEFAULT_PORT})")
    args = parser.parse_args()

    app = QtWidgets.QApplication(sys.argv)
    w = MainWindow(args.ip, args.port)
    w.show()
    sys.exit(app.exec_())


if __name__ == "__main__":
    main()

