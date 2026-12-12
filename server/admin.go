package main

import (
	"context"
	"crypto/subtle"
	"embed"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"log"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"sync"
	"time"
)

//go:embed public
var adminUI embed.FS

type administrator struct {
	Name, Salt string
	Hash       []byte
}

func (s store) adminPath() string { return filepath.Join(s.dir, "admin.json") }

func (s store) admin() (a administrator, err error) {
	b, err := os.ReadFile(s.adminPath())
	if err != nil {
		return a, err
	}
	if json.Unmarshal(b, &a) != nil || !usernamePattern.MatchString(a.Name) || len(a.Hash) != 32 || a.Salt == "" {
		err = errors.New("管理员配置无效")
	}
	return
}

func (s store) manageAdmin(args []string) error {
	if len(args) != 1 || (args[0] != "init" && args[0] != "rotate" && args[0] != "status") {
		return errors.New("admin init | rotate | status")
	}
	a, err := s.admin()
	if args[0] == "init" {
		if err == nil {
			fmt.Printf("管理员已初始化：%s，原密码保持不变。\n", a.Name)
			return nil
		}
		if !os.IsNotExist(err) {
			return err
		}
		a.Name = "admin-" + randomToken()[:8]
	} else {
		if err != nil {
			return err
		}
		if args[0] == "status" {
			fmt.Printf("管理员：%s\n", a.Name)
			return nil
		}
	}
	var password string
	letters, digits := regexp.MustCompile("[a-zA-Z]"), regexp.MustCompile("[0-9]")
	for !letters.MatchString(password) || !digits.MatchString(password) {
		password = randomToken()[:24]
	}
	a.Salt = randomToken()
	a.Hash = passwordHash(password, a.Salt)
	if err := s.put(s.adminPath(), a, args[0] == "rotate"); err != nil {
		return err
	}
	fmt.Printf("管理员：%s\n密码（仅本次显示）：%s\n", a.Name, password)
	return nil
}

type adminSession struct {
	salt  string
	until time.Time
}

type adminServer struct {
	*service
	mu            sync.Mutex
	sessions      map[string]adminSession
	attemptWindow time.Time
	attempts      int
	loginSlot     chan struct{}
}

func (s *service) startAdmin(ctx context.Context) (func(), error) {
	addr := env("RADAR_ADMIN_LISTEN", "127.0.0.1:8788")
	if addr == "off" {
		return func() {}, nil
	}
	if _, err := s.store.admin(); os.IsNotExist(err) {
		log.Print("管理后台未初始化。请在本机执行 admin init 后重启服务。")
		return func() {}, nil
	} else if err != nil {
		return nil, err
	}
	host, _, err := net.SplitHostPort(addr)
	if err != nil || !local(host) {
		return nil, errors.New("RADAR_ADMIN_LISTEN 只允许本机回环地址或 off")
	}
	if _, err := adminUI.ReadFile("public/admin/index.html"); err != nil {
		return nil, errors.New("未嵌入管理界面，请先运行 server/build.ps1")
	}
	ln, err := net.Listen("tcp", addr)
	if err != nil {
		return nil, err
	}
	srv := &http.Server{Handler: s.adminRoutes(), ReadHeaderTimeout: 5 * time.Second, ReadTimeout: 10 * time.Second, WriteTimeout: 15 * time.Second, IdleTimeout: 60 * time.Second, MaxHeaderBytes: 16 * 1024, BaseContext: func(net.Listener) context.Context { return ctx }}
	log.Printf("账号管理后台 http://%s/", ln.Addr())
	go func() {
		if err := srv.Serve(ln); err != nil && !errors.Is(err, http.ErrServerClosed) {
			log.Printf("管理后台已停止：%v", err)
		}
	}()
	return func() {
		stop, cancel := context.WithTimeout(context.Background(), 5*time.Second)
		defer cancel()
		srv.Shutdown(stop)
	}, nil
}

func (s *service) adminRoutes() http.Handler {
	a := &adminServer{service: s, sessions: make(map[string]adminSession), loginSlot: make(chan struct{}, 1)}
	m := http.NewServeMux()
	m.HandleFunc("POST /api/admin/login", a.login)
	m.HandleFunc("POST /api/admin/logout", a.require(a.logout))
	m.HandleFunc("GET /api/admin/viewers", a.require(a.list))
	m.HandleFunc("POST /api/admin/viewers", a.require(a.change))
	a.updateRoutes(m)
	m.HandleFunc("GET /api/", http.NotFound)
	ui, _ := fs.Sub(adminUI, "public/admin")
	m.Handle("GET /", http.FileServerFS(ui))
	protected := http.NewCrossOriginProtection().Handler(m)
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Cache-Control", "no-store")
		w.Header().Set("X-Content-Type-Options", "nosniff")
		w.Header().Set("Referrer-Policy", "no-referrer")
		w.Header().Set("Content-Security-Policy", "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; base-uri 'none'; object-src 'none'; frame-ancestors 'none'; form-action 'self'")
		if r.Method == "POST" && r.Header.Get("Content-Type") != "application/json" {
			fail(w, 415, "请使用 JSON 请求")
			return
		}
		protected.ServeHTTP(w, r)
	})
}

func readJSON(w http.ResponseWriter, r *http.Request, limit int64, in any) bool {
	d := json.NewDecoder(http.MaxBytesReader(w, r.Body, limit))
	d.DisallowUnknownFields()
	if d.Decode(in) != nil || d.Decode(new(any)) != io.EOF {
		fail(w, 400, "请求格式不正确")
		return false
	}
	return true
}

const adminCookie = "radar_admin"

func (a *adminServer) login(w http.ResponseWriter, r *http.Request) {
	select {
	case a.loginSlot <- struct{}{}:
		defer func() { <-a.loginSlot }()
	default:
		fail(w, 429, "请稍后重试")
		return
	}
	now := time.Now()
	if now.After(a.attemptWindow) {
		a.attempts = 0
		a.attemptWindow = now.Add(time.Minute)
	}
	if a.attempts >= 10 {
		fail(w, 429, "登录过于频繁，请稍后重试")
		return
	}
	a.attempts++
	var in struct{ Username, Password string }
	if !readJSON(w, r, 4096, &in) {
		return
	}
	user, err := a.store.admin()
	if err != nil || subtle.ConstantTimeCompare(user.Hash, passwordHash(in.Password, user.Salt)) != 1 || user.Name != in.Username {
		fail(w, 401, "管理员账号或密码不正确")
		return
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	for key, s := range a.sessions {
		if !s.until.After(now) || s.salt != user.Salt {
			delete(a.sessions, key)
		}
	}
	token := randomToken()
	a.sessions[digest(token)] = adminSession{user.Salt, now.Add(8 * time.Hour)}
	http.SetCookie(w, &http.Cookie{Name: adminCookie, Value: token, Path: "/api/admin/", HttpOnly: true, SameSite: http.SameSiteStrictMode, Secure: r.TLS != nil || r.Header.Get("X-Forwarded-Proto") == "https"})
	respond(w, 200, map[string]bool{"ok": true})
}

func (a *adminServer) require(next func(http.ResponseWriter, *http.Request, administrator)) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		c, err := r.Cookie(adminCookie)
		if err != nil || len(c.Value) != 43 {
			fail(w, 401, "请登录管理后台")
			return
		}
		a.mu.Lock()
		defer a.mu.Unlock()
		key := digest(c.Value)
		sess, ok := a.sessions[key]
		user, err := a.store.admin()
		if !ok || err != nil || sess.salt != user.Salt || !sess.until.After(time.Now()) {
			delete(a.sessions, key)
			fail(w, 401, "登录已失效，请重新登录")
			return
		}
		next(w, r, user)
	}
}

func (a *adminServer) logout(w http.ResponseWriter, r *http.Request, _ administrator) {
	c, _ := r.Cookie(adminCookie)
	delete(a.sessions, digest(c.Value))
	http.SetCookie(w, &http.Cookie{Name: adminCookie, Path: "/api/admin/", MaxAge: -1, HttpOnly: true, SameSite: http.SameSiteStrictMode})
	respond(w, 200, map[string]bool{"ok": true})
}
