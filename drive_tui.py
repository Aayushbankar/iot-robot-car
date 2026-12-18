#!/usr/bin/env python3
"""
drive_tui.py — TUI controller for Arduino Uno motor driver
Controls:  W = Forward    S = Reverse    A = Left pivot    D = Right pivot
           SPACE = Stop   Q = Quit        +/- = Speed up/down
           Runs with dialout group for /dev/ttyUSB0 access
"""

import curses
import serial
import time
import os
import sys

PORT = '/dev/ttyUSB0'
BAUD = 115200
FAILSAFE_MS = 500
HEARTBEAT_MS = 100  # resend command while held

class DriveTUI:
    def __init__(self, stdscr):
        self.stdscr = stdscr
        self.ser = None
        self.speed = 80
        self.current_cmd = 'STOP'
        self.last_send = 0
        self.running = True
        self.connected = False
        
        # curses setup
        curses.curs_set(0)          # hide cursor
        stdscr.nodelay(True)        # non-blocking getch
        stdscr.timeout(50)          # refresh rate ~20 fps
        stdscr.keypad(True)         # enable special keys
        
        # colors
        curses.start_color()
        curses.use_default_colors()
        curses.init_pair(1, curses.COLOR_GREEN, -1)   # connected
        curses.init_pair(2, curses.COLOR_RED, -1)     # disconnected
        curses.init_pair(3, curses.COLOR_YELLOW, -1)  # driving
        curses.init_pair(4, curses.COLOR_CYAN, -1)    # info
        curses.init_pair(5, curses.COLOR_WHITE, -1)   # normal

    def connect_serial(self):
        """Open serial port with dialout group"""
        try:
            self.ser = serial.Serial(PORT, BAUD, timeout=0.1)
            time.sleep(0.3)  # let Arduino reset settle
            # Drain startup messages
            while self.ser.in_waiting:
                self.ser.readline()
            self.connected = True
            return True
        except Exception as e:
            self.connected = False
            self.last_error = str(e)
            return False

    def send_cmd(self, cmd, speed=None):
        """Send command to Arduino"""
        if not self.connected or not self.ser:
            return False
        if speed is not None:
            self.speed = max(25, min(100, speed))
        
        if cmd == 'STOP':
            frame = "STOP:0\n"
        else:
            frame = f"{cmd}:{self.speed}\n"
        
        try:
            self.ser.write(frame.encode())
            self.ser.flush()
            # Read reply (non-blocking)
            reply = self.ser.readline().decode().strip()
            self.current_cmd = cmd
            self.last_send = time.time() * 1000
            return True
        except Exception as e:
            self.connected = False
            self.last_error = str(e)
            return False

    def heartbeat(self):
        """Resend current command if driving (failsafe prevention)"""
        if self.current_cmd != 'STOP' and self.connected:
            now = time.time() * 1000
            if now - self.last_send >= HEARTBEAT_MS:
                self.send_cmd(self.current_cmd)

    def read_replies(self):
        """Drain any pending replies"""
        if not self.connected or not self.ser:
            return
        while self.ser.in_waiting:
            try:
                line = self.ser.readline().decode().strip()
                if line:
                    self.last_reply = line
            except:
                pass

    def draw_ui(self):
        """Render the TUI"""
        self.stdscr.erase()
        h, w = self.stdscr.getmaxyx()
        
        # Title
        title = "🚗 RC CAR TUI CONTROLLER"
        self.stdscr.addstr(0, max(0, (w - len(title)) // 2), title, curses.A_BOLD | curses.color_pair(4))
        
        # Connection status
        if self.connected:
            status = "● CONNECTED"
            color = curses.color_pair(1) | curses.A_BOLD
        else:
            status = f"○ DISCONNECTED ({getattr(self, 'last_error', 'unknown')})"
            color = curses.color_pair(2) | curses.A_BOLD
        self.stdscr.addstr(1, 2, status, color)
        
        # Current command & speed
        cmd_display = {
            'FWD': '▲ FORWARD',
            'REV': '▼ REVERSE',
            'LEFT': '◄ LEFT PIVOT',
            'RIGHT': '► RIGHT PIVOT',
            'STOP': '■ STOP'
        }.get(self.current_cmd, self.current_cmd)
        
        if self.current_cmd != 'STOP':
            cmd_color = curses.color_pair(3) | curses.A_BOLD
        else:
            cmd_color = curses.color_pair(5)
        
        self.stdscr.addstr(3, 2, f"Command: {cmd_display}", cmd_color)
        self.stdscr.addstr(4, 2, f"Speed:   {self.speed}%", curses.color_pair(4))
        
        # Speed bar
        bar_width = 30
        filled = int(bar_width * self.speed / 100)
        bar = '█' * filled + '░' * (bar_width - filled)
        self.stdscr.addstr(5, 2, f"[{bar}] {self.speed}%", curses.color_pair(4))
        
        # Controls help
        help_lines = [
            ("W", "Forward"),
            ("S", "Reverse"),
            ("A", "Left Pivot"),
            ("D", "Right Pivot"),
            ("SPACE", "Stop"),
            ("+ / =", "Speed Up"),
            ("- / _", "Speed Down"),
            ("Q", "Quit"),
        ]
        
        start_y = 7
        self.stdscr.addstr(start_y, 2, "CONTROLS:", curses.A_UNDERLINE | curses.color_pair(4))
        for i, (key, desc) in enumerate(help_lines):
            y = start_y + 1 + i
            self.stdscr.addstr(y, 4, f"{key:>6}", curses.A_BOLD | curses.color_pair(5))
            self.stdscr.addstr(y, 12, f"→ {desc}", curses.color_pair(5))
        
        # Last reply
        if hasattr(self, 'last_reply'):
            self.stdscr.addstr(h - 2, 2, f"Last reply: {self.last_reply}", curses.color_pair(4))
        
        # Failsafe indicator
        if self.current_cmd != 'STOP':
            elapsed = time.time() * 1000 - self.last_send
            if elapsed > FAILSAFE_MS * 0.8:
                self.stdscr.addstr(h - 1, 2, f"⚠ FAILSAFE in {max(0, int((FAILSAFE_MS - elapsed)/1000))}s", curses.color_pair(2) | curses.A_BOLD)
        
        self.stdscr.refresh()

    def handle_input(self):
        """Process keyboard input"""
        key = self.stdscr.getch()
        if key == -1:
            return
        
        # WASD + Space + Q + Speed
        if key in (ord('w'), ord('W'), curses.KEY_UP):
            self.send_cmd('FWD')
        elif key in (ord('s'), ord('S'), curses.KEY_DOWN):
            self.send_cmd('REV')
        elif key in (ord('a'), ord('A'), curses.KEY_LEFT):
            self.send_cmd('LEFT')
        elif key in (ord('d'), ord('D'), curses.KEY_RIGHT):
            self.send_cmd('RIGHT')
        elif key in (ord(' '), 32):  # SPACE
            self.send_cmd('STOP')
        elif key in (ord('+'), ord('=')):
            self.send_cmd(self.current_cmd, self.speed + 5)
        elif key in (ord('-'), ord('_')):
            self.send_cmd(self.current_cmd, self.speed - 5)
        elif key in (ord('q'), ord('Q'), 27):  # Q or ESC
            self.running = False

    def run(self):
        """Main loop"""
        # Initial connection
        self.connect_serial()
        
        while self.running:
            # Reconnect if disconnected
            if not self.connected:
                time.sleep(1)
                self.connect_serial()
                continue
            
            self.handle_input()
            self.heartbeat()
            self.read_replies()
            self.draw_ui()
        
        # Cleanup: send STOP on exit
        if self.connected and self.ser:
            try:
                self.ser.write(b"STOP:0\n")
                self.ser.flush()
            except:
                pass

def main(stdscr):
    tui = DriveTUI(stdscr)
    tui.run()

if __name__ == '__main__':
    curses.wrapper(main)