package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	goversion "go/version"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"regexp"
	"runtime"
	"strings"
	"sync"
	"time"
)

const releasesURL = "https://api.github.com/repos/bunnya33/sub2api_monitor/releases?per_page=100"
const updateSocket = "/run/radar-server-update.sock"
const updateState = "/run/radar-server-deploy/update-state"

var stableVersion = regexp.MustCompile(`^(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})$`)
var taskPattern = regexp.MustCompile("^[0-9a-f]{64}$")

type release struct {
	Tag               string `json:"tag_name"`
	Draft, Prerelease bool
	Body              string
	Assets            []struct{ Name, Digest string }
}
type candidate struct {
	Version string `json:"version"`
	Notes   string `json:"notes"`
	SHA     string `json:"-"`
}

// Only complete, stable server releases for this architecture are eligible.
func latest(releases []release, arch string) candidate {
	var best candidate
	for _, r := range releases {
		v, ok := strings.CutPrefix(r.Tag, "server-v")
		if !ok || !stableVersion.MatchString(v) || r.Draft || r.Prerelease ||
			goversion.Compare("go"+v, "go"+version) <= 0 || goversion.Compare("go"+v, "go"+best.Version) <= 0 {
			continue
		}
		name := "radar-server-" + v + "-linux-" + arch
		var hash string
		var checksum bool
		for _, asset := range r.Assets {
			if asset.Name == name && strings.HasPrefix(asset.Digest, "sha256:") {
				hash = strings.TrimPrefix(asset.Digest, "sha256:")
			}
			if asset.Name == name+".sha256" {
				checksum = true
			}
		}
		if checksum && taskPattern.MatchString(hash) {
			best = candidate{v, r.Body, hash}
		}
	}
	return best
}

type updateChecker struct {
	mu      sync.Mutex
	target  candidate
	checked time.Time
}

func (u *updateChecker) check(ctx context.Context, force bool) (candidate, error) {
	u.mu.Lock()
	defer u.mu.Unlock()
	if !force && time.Since(u.checked) < 10*time.Minute {
		return u.target, nil
	}
	req, err := http.NewRequestWithContext(ctx, "GET", releasesURL, nil)
	if err != nil {
		return candidate{}, err
	}
	req.Header.Set("User-Agent", "Sub2API-Radar-Server/"+version)
	client := http.Client{Timeout: 8 * time.Second, CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}
	res, err := client.Do(req)
	if err != nil {
		return candidate{}, err
	}
	defer res.Body.Close()
	var all []release
	if res.StatusCode != 200 || json.NewDecoder(io.LimitReader(res.Body, 8<<20)).Decode(&all) != nil {
		return candidate{}, errors.New("GitHub release information unavailable")
	}
	u.target = latest(all, runtime.GOARCH)
	u.checked = time.Now()
	return u.target, nil
}

func helperReady() bool {
	st, err := os.Stat(updateSocket)
	return runtime.GOOS == "linux" && err == nil && st.Mode()&os.ModeSocket != 0
}

func taskState(id string) (string, string) {
	if !taskPattern.MatchString(id) {
		return "", ""
	}
	data, err := os.ReadFile(updateState)
	parts := strings.Fields(string(data))
	if err != nil || len(parts) != 3 || parts[0] != id || !stableVersion.MatchString(parts[1]) {
		return "", ""
	}
	return parts[1], parts[2]
}

// The privileged socket accepts only a release identity, never a URL, path or command.
func dispatchUpdate(action, id, v, hash string) error {
	c, err := net.DialTimeout("unix", updateSocket, 2*time.Second)
	if err != nil {
		return err
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(4 * time.Second))
	if _, err = fmt.Fprintf(c, "%s %s %s %s\n", action, id, v, hash); err != nil {
		return err
	}
	var answer string
	if _, err = fmt.Fscan(c, &answer); err != nil || answer != "accepted" {
		return errors.New("updater busy")
	}
	return nil
}

func (a *adminServer) updateRoutes(m *http.ServeMux) {
	checker := new(updateChecker)
	m.HandleFunc("GET /api/admin/update", a.require(func(w http.ResponseWriter, r *http.Request, _ administrator) {
		supported := helperReady()
		var c candidate
		var err error
		if supported {
			c, err = checker.check(r.Context(), r.URL.Query().Get("force") == "1")
			if err != nil {
				fail(w, 502, "无法获取 GitHub 发布信息，请稍后重试")
				return
			}
		}
		respond(w, 200, map[string]any{"supported": supported, "current": version, "target": c, "arch": runtime.GOARCH})
	}))
	m.HandleFunc("POST /api/admin/update", a.require(func(w http.ResponseWriter, r *http.Request, user administrator) {
		var in struct{ Action, ID, Version string }
		if !readJSON(w, r, 1024, &in) {
			return
		}
		if !helperReady() {
			fail(w, 409, "未启用 Linux 更新服务")
			return
		}
		var sha string
		switch in.Action {
		case "prepare":
			checker.mu.Lock()
			c, age := checker.target, time.Since(checker.checked)
			checker.mu.Unlock()
			if c.Version == "" || c.Version != in.Version || age > 15*time.Minute {
				fail(w, 409, "版本信息已过期，请重新检查")
				return
			}
			sha = c.SHA
			in.ID = digest(randomToken())
		case "apply":
			v, state := taskState(in.ID)
			if state != "ready" || v != in.Version {
				fail(w, 409, "请重新下载并校验版本")
				return
			}
			sha = "-"
		default:
			fail(w, 400, "不支持的更新操作")
			return
		}
		if err := dispatchUpdate(in.Action, in.ID, in.Version, sha); err != nil {
			fail(w, 409, "更新服务繁忙或任务已过期")
			return
		}
		log.Printf("管理员 %s：服务端 %s %s", user.Name, in.Action, in.Version)
		respond(w, 202, map[string]string{"id": in.ID})
	}))
	// A restart invalidates the login. A 256-bit task receipt permits only this result lookup.
	m.HandleFunc("POST /api/admin/update/result", func(w http.ResponseWriter, r *http.Request) {
		var in struct{ ID string }
		if !readJSON(w, r, 512, &in) {
			return
		}
		v, state := taskState(in.ID)
		if state == "" {
			fail(w, 404, "更新任务已失效")
			return
		}
		respond(w, 200, map[string]string{"state": state, "target": v, "current": version})
	})
}
