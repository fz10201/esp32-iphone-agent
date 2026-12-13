//go:build !windows

package daemon

import (
	"errors"
	"net"
	"os"
	"time"
)

// dialDaemon reaches the running daemon over its unix socket.
func dialDaemon(dir string, timeout time.Duration) (net.Conn, error) {
	return net.DialTimeout("unix", SocketPath(dir), timeout)
}

// listenDaemon opens the daemon socket (AF_UNIX).
func listenDaemon(dir string) (net.Listener, error) {
	path := SocketPath(dir)
	if c, err := dialDaemon(dir, time.Second); err == nil {
		c.Close()
		return nil, errors.New("a daemon is already running")
	}
	os.Remove(path)
	return net.Listen("unix", path)
}

// CleanupSocket removes the socket file as the daemon exits.
func CleanupSocket(dir string) { os.Remove(SocketPath(dir)) }
