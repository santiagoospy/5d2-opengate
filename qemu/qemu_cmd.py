#!/usr/bin/env python3
"""Envia comandos al monitor de qemu (telnet localhost:4444).

Ejemplos:
  qemu_cmd.py screendump /work/qemu-run/shot.ppm
  qemu_cmd.py sendkey delete        (boton borrar = menu de ML)
  qemu_cmd.py system_powerdown
"""
import socket
import sys
import time

cmd = " ".join(sys.argv[1:])
s = socket.create_connection(("localhost", 4444), timeout=5)
time.sleep(0.3)
s.recv(4096)
s.sendall((cmd + "\n").encode())
time.sleep(1.0)
try:
    print(s.recv(65536).decode(errors="replace"))
except socket.timeout:
    pass
s.close()
