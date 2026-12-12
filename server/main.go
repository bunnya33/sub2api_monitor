package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"net/url"
	"os"
	"os/signal"
	"strings"
	"sync"
	"syscall"
	"time"
)

const version = "0.8.1"

type service struct {
	store    store
	feed     *feed
	mu       sync.Mutex
	attempts int
	reset    time.Time
	slots    chan struct{}
}

func respond(w http.ResponseWriter, code int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(code)
	json.NewEncoder(w).Encode(v)
}
func fail(w http.ResponseWriter, code int, message string) {
	respond(w, code, map[string]any{"code": code, "message": message})
}
func (s *service) permit() bool {
	s.mu.Lock()
	defer s.mu.Unlock()
	if time.Now().After(s.reset) {
		s.reset = time.Now().Add(time.Minute)
		s.attempts = 0
	}
	s.attempts++
	return s.attempts <= 30
}
func (s *service) login(w http.ResponseWriter, r *http.Request) {
	if !s.permit() {
		fail(w, 429, "登录过于频繁，请稍后重试")
		return
	}
	select {
	case s.slots <- struct{}{}:
		defer func() { <-s.slots }()
	default:
		fail(w, 429, "登录繁忙，请稍后重试")
		return
	}
	var in struct{ Username, Password string }
	b, err := io.ReadAll(http.MaxBytesReader(w, r.Body, 4096))
	if err != nil || json.Unmarshal(b, &in) != nil || !usernamePattern.MatchString(in.Username) || in.Password == "" {
		fail(w, 400, "请填写查看账号和密码")
		return
	}
	t, err := s.store.login(in.Username, in.Password)
	if err != nil {
		fail(w, 401, "查看账号或密码不正确")
		return
	}
	respond(w, 200, map[string]any{"token": t, "role": "viewer"})
}
func bearer(r *http.Request) string {
	value, ok := strings.CutPrefix(r.Header.Get("Authorization"), "Bearer ")
	if !ok {
		return ""
	}
	return value
}
func (s *service) snapshot(w http.ResponseWriter, r *http.Request) {
	token := bearer(r)
	data, changed := s.feed.read()
	v, ok := s.store.authorize(token)
	if !ok {
		fail(w, 401, "查看会话已失效，请重新登录")
		return
	}
	if r.URL.Query().Get("after") == data.Revision {
		select {
		case <-r.Context().Done():
			return
		case <-changed:
		case <-time.After(20 * time.Second):
		}
		data, _ = s.feed.read()
		v, ok = s.store.authorize(token)
		if !ok {
			fail(w, 401, "查看会话已失效，请重新登录")
			return
		}
		if r.URL.Query().Get("after") == data.Revision {
			respond(w, 200, map[string]bool{"unchanged": true})
			return
		}
	}
	visible := make([]account, 0)
	for _, a := range data.Accounts {
		if v.allows(a.ID) {
			visible = append(visible, a)
		}
	}
	data.Accounts = visible
	respond(w, 200, data)
}
func (s *service) routes() http.Handler {
	m := http.NewServeMux()
	m.HandleFunc("GET /health", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, version) })
	m.HandleFunc("POST /api/v1/viewer/login", s.login)
	m.HandleFunc("GET /api/v1/viewer/snapshot", s.snapshot)
	m.HandleFunc("POST /api/v1/viewer/logout", func(w http.ResponseWriter, r *http.Request) {
		token := bearer(r)
		if len(token) != 43 {
			fail(w, 401, "无效会话")
			return
		}
		if err := os.Remove(s.store.sessionPath(token)); err != nil && !os.IsNotExist(err) {
			fail(w, 500, "注销失败")
			return
		}
		respond(w, 200, map[string]bool{"ok": true})
	})
	return m
}
func env(key, fallback string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return fallback
}
func local(host string) bool { return host == "localhost" || net.ParseIP(host).IsLoopback() }
func start() error {
	if len(os.Args) == 2 && os.Args[1] == "version" {
		fmt.Println(version)
		return nil
	}
	st := store{env("RADAR_DATA_DIR", "./data")}
	if err := os.MkdirAll(st.dir, 0700); err != nil {
		return err
	}
	if len(os.Args) > 1 {
		if os.Args[1] == "admin" {
			return st.manageAdmin(os.Args[2:])
		}
		if os.Args[1] == "viewer" {
			return st.manage(os.Args[2:])
		}
		if os.Args[1] != "serve" || len(os.Args) > 2 {
			return errors.New("usage: radar-server [serve|viewer|admin|version]")
		}
	}
	base := strings.TrimSuffix(strings.TrimRight(os.Getenv("SUB2API_URL"), "/"), "/api/v1")
	u, err := url.Parse(base)
	if err != nil || u.Hostname() == "" || u.User != nil || u.RawQuery != "" || u.Fragment != "" || (u.Scheme != "https" && !(u.Scheme == "http" && local(u.Hostname()))) {
		return errors.New("SUB2API_URL 需要 HTTPS 地址或本机 HTTP 地址")
	}
	key := strings.TrimSpace(os.Getenv("SUB2API_ADMIN_KEY"))
	if key == "" {
		return errors.New("未设置 SUB2API_ADMIN_KEY")
	}
	interval, err := time.ParseDuration(env("RADAR_INTERVAL", "60s"))
	if err != nil || interval < 5*time.Second || interval > 24*time.Hour {
		return errors.New("RADAR_INTERVAL 范围为 5s 至 24h")
	}
	listen := env("RADAR_LISTEN", "127.0.0.1:8787")
	host, _, err := net.SplitHostPort(listen)
	if err != nil || !local(host) {
		return errors.New("RADAR_LISTEN 只允许本机监听，请使用 HTTPS 反向代理对外提供服务")
	}
	f := newFeed(interval)
	c := collector{base: base, key: key, feed: f, client: &http.Client{Timeout: 15 * time.Second, CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}}
	s := service{store: st, feed: f, slots: make(chan struct{}, 2)}
	ctx, cancel := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer cancel()
	server := &http.Server{Addr: listen, Handler: s.routes(), ReadHeaderTimeout: 5 * time.Second, ReadTimeout: 10 * time.Second, WriteTimeout: 30 * time.Second, IdleTimeout: 60 * time.Second, MaxHeaderBytes: 16 * 1024, BaseContext: func(net.Listener) context.Context { return ctx }}
	ln, err := net.Listen("tcp", listen)
	if err != nil {
		return err
	}
	defer ln.Close()
	stopAdmin, err := s.startAdmin(ctx)
	if err != nil {
		return err
	}
	defer stopAdmin()
	log.Printf("Radar Server %s 监听 %s，采集间隔 %v", version, ln.Addr(), interval)
	go c.run(ctx, interval)
	go func() {
		for ctx.Err() == nil {
			st.cleanSessions()
			select {
			case <-ctx.Done():
				return
			case <-time.After(6 * time.Hour):
			}
		}
	}()
	stopped := make(chan struct{})
	go func() {
		<-ctx.Done()
		end, stop := context.WithTimeout(context.Background(), 5*time.Second)
		defer stop()
		server.Shutdown(end)
		close(stopped)
	}()
	if err := server.Serve(ln); err != nil && !errors.Is(err, http.ErrServerClosed) {
		return err
	}
	<-stopped
	return nil
}
func main() {
	if err := start(); err != nil {
		log.Fatal(err)
	}
}
