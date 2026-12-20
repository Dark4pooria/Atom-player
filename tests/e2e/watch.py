"""Notices what a process should not do: connections, open ports, other programs, foreign DLLs, writing, using up memory.

Used by test_security.py and tests/attack_engine.py. Looks only at processes that the tests started.
"""
import ctypes
import os
import socket
import struct
import threading
import time
from contextlib import contextmanager, suppress
from ctypes import wintypes as w
from pathlib import Path

from win32 import kernel32, private_bytes, psapi

iphlpapi = ctypes.WinDLL("iphlpapi")
AF_INET, AF_INET6 = 2, 23
TCP_LISTEN = 2
SMB_PORT = 445
# SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX: a crash ends the process without a window on the user's screen.
QUIET_ERRORS = 0x8003


class IoCounters(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint64) for name in ("reads", "writes", "others", "read_bytes", "written_bytes", "other_bytes")]


class JobCounters(ctypes.Structure):
    _fields_ = [("times", ctypes.c_int64 * 4), ("page_faults", w.DWORD), ("total_processes", w.DWORD), ("active_processes", w.DWORD), ("terminated_processes", w.DWORD)]


class BasicLimits(ctypes.Structure):
    _fields_ = [("process_time", ctypes.c_int64), ("job_time", ctypes.c_int64), ("flags", w.DWORD), ("min_set", ctypes.c_size_t), ("max_set", ctypes.c_size_t),
                ("active", w.DWORD), ("affinity", ctypes.c_size_t), ("priority", w.DWORD), ("scheduling", w.DWORD), ("io", ctypes.c_uint64 * 6),
                ("process_memory", ctypes.c_size_t), ("job_memory", ctypes.c_size_t), ("peak_process_memory", ctypes.c_size_t), ("peak_job_memory", ctypes.c_size_t)]


for function, result, arguments in [
    (kernel32.CreateJobObjectW, w.HANDLE, [ctypes.c_void_p, w.LPCWSTR]), (kernel32.AssignProcessToJobObject, w.BOOL, [w.HANDLE, w.HANDLE]),
    (kernel32.SetInformationJobObject, w.BOOL, [w.HANDLE, ctypes.c_int, ctypes.c_void_p, w.DWORD]),
    (kernel32.QueryInformationJobObject, w.BOOL, [w.HANDLE, ctypes.c_int, ctypes.c_void_p, w.DWORD, ctypes.c_void_p]),
    (kernel32.GetProcessIoCounters, w.BOOL, [w.HANDLE, ctypes.POINTER(IoCounters)]), (kernel32.SetErrorMode, w.UINT, [w.UINT]),
    (psapi.EnumProcessModulesEx, w.BOOL, [w.HANDLE, ctypes.POINTER(w.HMODULE), w.DWORD, ctypes.POINTER(w.DWORD), w.DWORD]),
    (psapi.GetModuleFileNameExW, w.DWORD, [w.HANDLE, w.HMODULE, w.LPWSTR, w.DWORD]),
    (iphlpapi.GetExtendedTcpTable, w.DWORD, [ctypes.c_void_p, ctypes.POINTER(w.DWORD), w.BOOL, w.ULONG, ctypes.c_int, w.ULONG]),
    (iphlpapi.GetExtendedUdpTable, w.DWORD, [ctypes.c_void_p, ctypes.POINTER(w.DWORD), w.BOOL, w.ULONG, ctypes.c_int, w.ULONG]),
]:
    function.restype, function.argtypes = result, arguments


# ---------------------------------------------------------------------------------------------------- network

def _rows(function, family: int, table: int, row: str) -> list[tuple]:
    size = w.DWORD(1 << 16)
    while True:
        buffer = ctypes.create_string_buffer(size.value)
        error = function(buffer, ctypes.byref(size), False, family, table, 0)
        if error == 0:
            break
        if error != 122:        # ERROR_INSUFFICIENT_BUFFER
            raise ctypes.WinError(error)
    count, = struct.unpack_from("<I", buffer)
    return [struct.unpack_from(row, buffer, 4 + i * struct.calcsize(row)) for i in range(count)]


def _port(stored: int) -> int:
    return socket.ntohs(stored & 0xFFFF)


def sockets(pid: int) -> set[tuple[str, int, int]]:
    """Every socket of one process: (kind, own port, port of the other side)."""
    found = set()
    for state, _, local, _, remote, owner in _rows(iphlpapi.GetExtendedTcpTable, AF_INET, 5, "<6I"):
        if owner == pid:
            found.add(("tcp listening" if state == TCP_LISTEN else "tcp", _port(local), 0 if state == TCP_LISTEN else _port(remote)))
    for _, _, local, _, _, remote, state, owner in _rows(iphlpapi.GetExtendedTcpTable, AF_INET6, 5, "<16sII16sIIII"):
        if owner == pid:
            found.add(("tcp6 listening" if state == TCP_LISTEN else "tcp6", _port(local), 0 if state == TCP_LISTEN else _port(remote)))
    found |= {("udp", _port(local), 0) for _, local, owner in _rows(iphlpapi.GetExtendedUdpTable, AF_INET, 1, "<3I") if owner == pid}
    found |= {("udp6", _port(local), 0) for _, _, local, owner in _rows(iphlpapi.GetExtendedUdpTable, AF_INET6, 1, "<16sIII") if owner == pid}
    return found


def share_connections() -> set[int]:
    """Ports of this PC that talk to its own file sharing service. Windows itself owns them, whoever opened the path,
    so a program that uses such a share at the same time looks the same."""
    own = socket.ntohl(struct.unpack("=I", socket.inet_aton("127.0.0.1"))[0])
    return {_port(local) for _, _, local, remote_address, remote, _ in _rows(iphlpapi.GetExtendedTcpTable, AF_INET, 5, "<6I")
            if _port(remote) == SMB_PORT and socket.ntohl(remote_address) == own}


class Listener:
    """Accepts everything on one port of 127.0.0.1, answers "not found" and notes who asked for what."""

    def __init__(self, port: int):
        self.requests: list[str] = []
        self._tcp = socket.create_server(("127.0.0.1", port), reuse_port=False)
        self._udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._udp.bind(("127.0.0.1", self._tcp.getsockname()[1]))
        self.port = self._tcp.getsockname()[1]
        threading.Thread(target=self._accept, daemon=True).start()
        threading.Thread(target=self._receive, daemon=True).start()

    def _accept(self) -> None:
        while True:
            try:
                connection, _ = self._tcp.accept()
            except OSError:
                return
            with connection:
                self.requests.append("tcp")
                try:
                    connection.settimeout(1)
                    self.requests[-1] += " " + connection.recv(300).partition(b"\r\n")[0].decode("ascii", "replace")
                    connection.sendall(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
                except OSError:
                    pass

    def _receive(self) -> None:
        while True:
            try:
                data, _ = self._udp.recvfrom(2048)
            except OSError:
                return
            self.requests.append(f"udp {data[:40]!r}")

    def __enter__(self) -> "Listener":
        return self

    def __exit__(self, *_) -> None:
        self._tcp.close()
        self._udp.close()


# ---------------------------------------------------------------------------------------------------- one process

def modules(handle: int) -> list[Path]:
    handles, needed = (w.HMODULE * 2048)(), w.DWORD()
    if not psapi.EnumProcessModulesEx(handle, handles, ctypes.sizeof(handles), ctypes.byref(needed), 3):
        raise ctypes.WinError(ctypes.get_last_error())
    name, paths = ctypes.create_unicode_buffer(32768), []
    for module in handles[:needed.value // ctypes.sizeof(w.HMODULE)]:
        if psapi.GetModuleFileNameExW(handle, module, name, len(name)):
            paths.append(Path(name.value))
    return paths


def written_bytes(handle: int) -> int:
    counters = IoCounters()
    if not kernel32.GetProcessIoCounters(handle, ctypes.byref(counters)):
        raise ctypes.WinError(ctypes.get_last_error())
    return counters.written_bytes


class Watch:
    """Looks at a running process every few milliseconds. Start it right after the process.

    The memory limit protects the person at this PC: Windows refuses to give the process more than that.
    """

    def __init__(self, process, memory_limit_mb: int = 6000, own_ports: frozenset[int] = frozenset()):
        self.handle, self.pid = int(process._handle), process.pid
        self.sockets: set[tuple[str, int, int]] = set()
        self.modules: set[Path] = set()
        self.peak_mb = 0.0
        self._own_ports = own_ports                     # of the test's own update feed
        self._shares_before = share_connections()
        self.share_used = False
        self._job = kernel32.CreateJobObjectW(None, None)
        limits = BasicLimits(flags=0x2000 | 0x100, process_memory=memory_limit_mb << 20)       # end with this process; limit per process
        if not (kernel32.SetInformationJobObject(self._job, 9, ctypes.byref(limits), ctypes.sizeof(limits)) and kernel32.AssignProcessToJobObject(self._job, self.handle)):
            raise ctypes.WinError(ctypes.get_last_error())
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _run(self) -> None:
        while not self._stop.is_set():
            self.look()
            self._stop.wait(0.03)

    def look(self) -> None:
        try:
            self.peak_mb = max(self.peak_mb, private_bytes(self.handle) / 1e6)
        except OSError:
            return              # the process has ended
        self.sockets |= {s for s in sockets(self.pid) if s[2] not in self._own_ports}
        self.share_used |= bool(share_connections() - self._shares_before)
        with suppress(OSError):         # the list cannot be read while the process starts or loads something
            self.modules.update(modules(self.handle))

    def take_peak(self) -> float:
        """The most private memory, in MB, since the last call."""
        self.look()
        peak, self.peak_mb = self.peak_mb, 0.0
        return peak

    @property
    def started_programs(self) -> int:
        """How many processes this one ever started, also those that have ended."""
        counters = JobCounters()
        if not kernel32.QueryInformationJobObject(self._job, 1, ctypes.byref(counters), ctypes.sizeof(counters), None):
            raise ctypes.WinError(ctypes.get_last_error())
        return counters.total_processes - 1

    def stop(self) -> None:
        self._stop.set()
        self._thread.join()


# ---------------------------------------------------------------------------------------------------- files and surroundings

def files_below(folder: Path) -> dict[str, tuple[int, int]]:
    """Every file with its size and time of change."""
    found = {}
    for directory, _, names in os.walk("\\\\?\\" + str(folder)):
        for name in names:
            path = os.path.join(directory, name)
            try:
                facts = os.stat(path)
            except OSError:
                continue
            found[path[4:]] = (facts.st_size, facts.st_mtime_ns)
    return found


def changed_files(before: dict, after: dict) -> list[str]:
    return sorted(path for path in before.keys() | after.keys() if before.get(path) != after.get(path))


@contextmanager
def surroundings(folder: Path):
    """Starts processes inside with folder as current directory and as temp folder, and without error windows."""
    folder.mkdir(parents=True, exist_ok=True)
    old_folder, old_values = os.getcwd(), {name: os.environ.get(name) for name in ("TEMP", "TMP")}
    old_mode = kernel32.SetErrorMode(QUIET_ERRORS)
    os.chdir(folder)
    os.environ |= {name: str(folder) for name in old_values}
    try:
        yield folder
    finally:
        os.chdir(old_folder)
        kernel32.SetErrorMode(old_mode)
        for name, value in old_values.items():
            if value is None:
                del os.environ[name]
            else:
                os.environ[name] = value


def wait_for_shares_to_close(timeout: float = 30) -> None:
    """Windows keeps a connection to a share open for some seconds after the last use."""
    end = time.monotonic() + timeout
    while share_connections() and time.monotonic() < end:
        time.sleep(0.5)
