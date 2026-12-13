//go:build windows

package daemon

import (
	"errors"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

// Windows: the daemon listens on a TCP loopback port instead of an AF_UNIX socket.
// Go's AF_UNIX listener leaves its socket file behind when the process exits; the
// file can neither be deleted nor rebound (bind fails with WSAEADDRINUSE), which
// used to brick the daemon until the whole config dir was abandoned. daemon.port
// is a plain file: it deletes and overwrites cleanly.

func portPath(dir string) string { return filepath.Join(dir, "daemon.port") }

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

// portListener removes the port file when closed.
type portListener struct {
	net.Listener
	file string
}

func (l *portListener) Close() error {
	err := l.Listener.Close()
	os.Remove(l.file)
	return err
}

// listenDaemon opens a loopback TCP listener and publishes its port atomically.
func listenDaemon(dir string) (net.Listener, error) {
	if c, err := dialDaemon(dir, time.Second); err == nil {
		c.Close()
		return nil, errors.New("a daemon is already running")
	}
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return nil, err
	}
	tmp := portPath(dir) + ".tmp"
	if err := os.WriteFile(tmp, []byte(strconv.Itoa(l.Addr().(*net.TCPAddr).Port)), 0o600); err != nil {
		l.Close()
		return nil, err
	}
	if err := os.Rename(tmp, portPath(dir)); err != nil {
		l.Close()
		return nil, err
	}
	return &portListener{l, portPath(dir)}, nil
}

// CleanupSocket removes the port file as the daemon exits.
func CleanupSocket(dir string) { os.Remove(portPath(dir)) }
