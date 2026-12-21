// SPDX-License-Identifier: GPL-3.0-or-later
// The mobile process exposes no command line options for configuration URLs,
// external scripts or updates. Its private socket is inherited from the app.
package main

import (
	"encoding/binary"
	"io"
	"os"
	"os/signal"
	"path/filepath"
	"syscall"

	"github.com/metacubex/mihomo/constant"
	"github.com/metacubex/mihomo/hub"
	"github.com/metacubex/mihomo/hub/executor"
	"github.com/metacubex/mihomo/tunnel"
)

func main() {
	if len(os.Args) != 3 || !filepath.IsAbs(os.Args[1]) {
		os.Exit(2)
	}
	constant.SetHomeDir(os.Args[1])
	var count uint32
	if binary.Read(os.Stdin, binary.LittleEndian, &count) != nil || count == 0 || count > 24<<20 {
		os.Exit(2)
	}
	data := make([]byte, count)
	if _, err := io.ReadFull(os.Stdin, data); err != nil {
		os.Exit(2)
	}
	if os.Args[2] == "validate" {
		if _, err := executor.ParseWithBytes(data); err != nil {
			os.Exit(1)
		}
		return
	}
	if os.Args[2] != "run" || hub.Parse(data) != nil {
		os.Exit(1)
	}
	clear(data)
	defer executor.Shutdown()
	done := make(chan os.Signal, 1)
	signal.Notify(done, syscall.SIGTERM, syscall.SIGINT)
	closed := make(chan struct{})
	go func() {
		defer close(closed)
		// The upstream Android build keeps HTTP config changes disabled.
		// Only the parent can choose one of these three predefined modes.
		options := [...]tunnel.TunnelMode{tunnel.Rule, tunnel.Global, tunnel.Direct}
		var item [1]byte
		for {
			if _, err := io.ReadFull(os.Stdin, item[:]); err != nil || int(item[0]) >= len(options) {
				return
			}
			tunnel.SetMode(options[item[0]])
			if _, err := os.Stdin.Write(item[:]); err != nil {
				return
			}
		}
	}()
	select {
	case <-done:
	case <-closed:
	}
}
