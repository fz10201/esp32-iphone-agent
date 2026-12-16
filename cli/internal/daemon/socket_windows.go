//go:build windows

package daemon

import (
	"errors"
	"fmt"
	"hash/fnv"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"golang.org/x/sys/windows"
)

// Windows: the daemon listens on a TCP loopback port instead of an AF_UNIX socket.
// Go's AF_UNIX listener leaves its socket file behind when the process exits; the
// file can neither be deleted nor rebound (bind fails with WSAEADDRINUSE), which
// used to brick the daemon until the whole config dir was abandoned. daemon.port
// is a plain file: it deletes and overwrites cleanly.

func portPath(dir string) string { return filepath.Join(dir, "daemon.port") }

// daemonMutex serializes daemon startup per config dir (qunkong Batch D GO-4): two spawners
// racing — the console and a worker, or a retried ensure — both used to pass the port-file
// check, both listened, and the second one's publish orphaned the first. The handle is held
// for the daemon's life; a dead process abandons it, which WaitForSingleObject treats as owned.
func daemonMutex(dir string) (windows.Handle, error) {
	abs, err := filepath.Abs(dir)
	if err != nil {
		abs = dir
	}
	h := fnv.New32a()
	h.Write([]byte(strings.ToLower(abs)))
	name, err := windows.UTF16PtrFromString(fmt.Sprintf(`Local\esp32agent-daemon-%08x`, h.Sum32()))
	if err != nil {
		return 0, err
	}
	// ERROR_ALREADY_EXISTS is success: the handle then names the existing mutex, and ownership
	// is decided by the wait below, not by who created it first.
	mu, err := windows.CreateMutex(nil, false, name)
	if err != nil && err != windows.ERROR_ALREADY_EXISTS {
		return 0, err
	}
	return mu, nil
}

// dialDaemon reaches the running daemon: its loopback port is in the port file.
// No (readable) port file means no daemon; the caller then spawns one.
func dialDaemon(dir string, timeout time.Duration) (net.Conn, error) {
	data, err := os.ReadFile(portPath(dir))
	if err != nil {
		return nil, err
	}
	port := strings.TrimSpace(string(data))
	if n, err := strconv.Atoi(port); err != nil || n <= 0 || n > 65535 {
		return nil, errors.New("corrupt daemon.port")
	}
	return net.DialTimeout("tcp", "127.0.0.1:"+port, timeout)
}

// portListener removes the port file and drops the startup mutex when closed.
type portListener struct {
	net.Listener
	file string
	mu   windows.Handle
}

func (l *portListener) Close() error {
	err := l.Listener.Close()
	os.Remove(l.file)
	if l.mu != 0 {
		windows.ReleaseMutex(l.mu)
		windows.CloseHandle(l.mu)
		l.mu = 0
	}
	return err
}

// listenDaemon opens a loopback TCP listener and publishes its port atomically.
func listenDaemon(dir string) (net.Listener, error) {
	mu, err := daemonMutex(dir)
	if err != nil {
		return nil, err
	}
	// Take ownership before looking at the port file: the check-then-listen sequence is no
	// longer racy while the mutex is held (a crashed daemon's mutex comes back as abandoned).
	r, werr := windows.WaitForSingleObject(mu, 0)
	if werr != nil || (r != windows.WAIT_OBJECT_0 && r != uint32(windows.WAIT_ABANDONED)) {
		windows.CloseHandle(mu)
		return nil, errors.New("a daemon is already running")
	}
	release := func() {
		windows.ReleaseMutex(mu)
		windows.CloseHandle(mu)
	}
	if c, err := dialDaemon(dir, time.Second); err == nil {
		c.Close()
		release()
		return nil, errors.New("a daemon is already running")
	}
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		release()
		return nil, err
	}
	tmp := portPath(dir) + ".tmp"
	if err := os.WriteFile(tmp, []byte(strconv.Itoa(l.Addr().(*net.TCPAddr).Port)), 0o600); err != nil {
		l.Close()
		release()
		return nil, err
	}
	if err := os.Rename(tmp, portPath(dir)); err != nil {
		l.Close()
		release()
		return nil, err
	}
	return &portListener{Listener: l, file: portPath(dir), mu: mu}, nil
}

// CleanupSocket removes the port file as the daemon exits.
func CleanupSocket(dir string) { os.Remove(portPath(dir)) }
