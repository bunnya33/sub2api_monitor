package main

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

func TestAdminIsolationAndAccountLifecycle(t *testing.T) {
	st := store{t.TempDir()}
	admin := administrator{Name: "operator", Salt: randomToken()}
	admin.Hash = passwordHash("test-password", admin.Salt)
	if err := st.put(st.adminPath(), admin, false); err != nil {
		t.Fatal(err)
	}
	f := newFeed(time.Minute)
	f.publish(snapshot{Accounts: []account{{fields: fields{ID: 1, Name: "North"}, Plan: "private-plan"}, {fields: fields{ID: 2, Name: "South"}}}})
	s := &service{store: st, feed: f, slots: make(chan struct{}, 2)}
	panel, public := s.adminRoutes(), s.routes()
	var cookie *http.Cookie
	call := func(handler http.Handler, method, path, body string, code int) *httptest.ResponseRecorder {
		t.Helper()
		req := httptest.NewRequest(method, path, strings.NewReader(body))
		req.Header.Set("Content-Type", "application/json")
		if cookie != nil {
			req.AddCookie(cookie)
		}
		rec := httptest.NewRecorder()
		handler.ServeHTTP(rec, req)
		if rec.Code != code {
			t.Fatalf("%s got %d, wanted %d", path, rec.Code, code)
		}
		return rec
	}
	const list = "/api/admin/viewers"
	call(public, "GET", list, "", 404)
	call(panel, "GET", list, "", 401)
	call(panel, "POST", list, `{"action":"create","name":"guest","all":true}`, 401)
	call(panel, "POST", "/api/admin/login", `{"username":"operator","password":"wrong"}`, 401)
	auth := call(panel, "POST", "/api/admin/login", `{"username":"operator","password":"test-password"}`, 200)
	cookie = auth.Result().Cookies()[0]
	if !cookie.HttpOnly || cookie.SameSite != http.SameSiteStrictMode || cookie.Path != "/api/admin/" {
		t.Fatal("unexpected cookie flags")
	}
	call(public, "GET", "/api/v1/viewer/snapshot", "", 401)
	cross := httptest.NewRequest("POST", list, strings.NewReader(`{"action":"create","name":"guest","all":true}`))
	cross.Header.Set("Content-Type", "application/json")
	cross.Header.Set("Origin", "https://other.invalid")
	cross.AddCookie(cookie)
	forbidden := httptest.NewRecorder()
	panel.ServeHTTP(forbidden, cross)
	if forbidden.Code != 403 {
		t.Fatal("cross-site request not rejected")
	}
	call(panel, "POST", list, `{"action":"create","name":"guest","ids":[999]}`, 400)
	call(panel, "POST", list, `{"action":"create","name":"guest","all":true,"ids":[1]}`, 400)
	result := call(panel, "POST", list, `{"action":"create","name":"guest","ids":[1]}`, 200)
	var issued struct{ Password string }
	if json.Unmarshal(result.Body.Bytes(), &issued) != nil || issued.Password == "" {
		t.Fatal("missing password")
	}
	call(panel, "POST", list, `{"action":"create","name":"guest","all":true}`, 409)
	token, err := st.login("guest", issued.Password)
	if err != nil {
		t.Fatal(err)
	}
	originalCookie := cookie
	cookie = &http.Cookie{Name: adminCookie, Value: token}
	call(panel, "GET", list, "", 401)
	cookie = originalCookie
	raw := call(panel, "GET", list, "", 200).Body.String()
	v, _ := st.viewer("guest")
	for _, secret := range []string{admin.Salt, v.Salt, v.Generation, token, issued.Password, "private-plan", "Hash", "Salt"} {
		if strings.Contains(raw, secret) {
			t.Fatal("confidential data returned")
		}
	}
	mutate := func(action string, v viewer, code int) {
		t.Helper()
		data, _ := json.Marshal(adminAction{Action: action, Name: v.Name, Revision: info(v).Revision, IDs: []int{2}})
		call(panel, "POST", list, string(data), code)
	}
	_, wait := f.read()
	mutate("scope", v, 200)
	select {
	case <-wait:
	default:
		t.Fatal("subscribers not notified")
	}
	mutate("delete", v, 409)
	v, ok := st.authorize(token)
	if !ok || v.allows(1) || !v.allows(2) {
		t.Fatal("session retained stale permissions")
	}
	mutate("disable", v, 200)
	if _, ok := st.authorize(token); ok {
		t.Fatal("disabled session still valid")
	}
	if _, err := st.login("guest", issued.Password); err == nil {
		t.Fatal("disabled login")
	}
	v, _ = st.viewer("guest")
	mutate("enable", v, 200)
	if _, ok := st.authorize(token); ok {
		t.Fatal("revoked session restored")
	}
	if _, err := st.login("guest", issued.Password); err != nil {
		t.Fatal(err)
	}
	v, _ = st.viewer("guest")
	mutate("rotate", v, 200)
	if _, err := st.login("guest", issued.Password); err == nil {
		t.Fatal("old password still valid")
	}
	if err := st.put(st.adminPath(), administrator{Name: admin.Name, Salt: randomToken(), Hash: admin.Hash}, true); err != nil {
		t.Fatal(err)
	}
	call(panel, "GET", list, "", 401)
}

func TestAdminListenerRestrictions(t *testing.T) {
	st := store{t.TempDir()}
	s := service{store: st}
	t.Setenv("RADAR_ADMIN_LISTEN", "0.0.0.0:8788")
	if _, err := s.startAdmin(t.Context()); err != nil {
		t.Fatal("uninitialized admin should be disabled")
	}
	if err := st.put(st.adminPath(), administrator{Name: "test", Salt: randomToken(), Hash: make([]byte, 32)}, false); err != nil {
		t.Fatal(err)
	}
	if _, err := s.startAdmin(t.Context()); err == nil {
		t.Fatal("public listener permitted")
	}
	t.Setenv("RADAR_ADMIN_LISTEN", "off")
	if _, err := s.startAdmin(t.Context()); err != nil {
		t.Fatal(err)
	}
}
