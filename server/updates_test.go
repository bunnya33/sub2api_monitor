package main

import (
	"strings"
	"testing"
)

func TestLatestServerRelease(t *testing.T) {
	makeRelease := func(v, arch string) release {
		name := "radar-server-" + v + "-linux-" + arch
		return release{Tag: "server-v" + v, Assets: []struct{ Name, Digest string }{
			{name, "sha256:" + strings.Repeat("7", 64)}, {name + ".sha256", ""},
		}}
	}
	draft, pre, missing, desktop := makeRelease("7.0.0", "amd64"), makeRelease("8.0.0", "amd64"), makeRelease("9.0.0", "amd64"), makeRelease("10.0.0", "amd64")
	draft.Draft = true
	pre.Prerelease = true
	missing.Assets = missing.Assets[:1]
	desktop.Tag = "v10.0.0"
	items := []release{draft, pre, missing, desktop, makeRelease("11.0.0", "arm64"), makeRelease("12.0.0-beta", "amd64"), makeRelease(version, "amd64")}
	if got := latest(items, "amd64"); got.Version != "" {
		t.Fatalf("invalid update: %+v", got)
	}
	items = append(items, makeRelease("3.10.0", "amd64"), makeRelease("3.9.0", "amd64"))
	if got := latest(items, "amd64"); got.Version != "3.10.0" {
		t.Fatalf("incorrect selection: %+v", got)
	}
}
