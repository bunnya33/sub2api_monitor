package main

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"sync/atomic"
	"testing"
	"time"
)

func TestViewerIsolationAndCollection(t *testing.T) {
	var calls atomic.Int32
	var outage atomic.Bool
	var usageDown atomic.Bool
	upstream := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		calls.Add(1)
		if r.Method != "GET" || r.Header.Get("x-api-key") != "admin-secret" {
			t.Error("invalid upstream request")
			w.WriteHeader(403)
			return
		}
		if outage.Load() {
			w.WriteHeader(503)
			return
		}
		var data string
		switch r.URL.Path {
		case "/api/v1/admin/accounts":
			if r.URL.Query().Get("page") == "1" {
				data = `{"total":2,"items":[{"id":10,"name":"one","type":"oauth","platform":"openai","credentials":{"access_token":"upstream-secret","plan_type":"prolite","subscription_expires_at":"2027-01-01T10:15:00Z"},"extra":{"privacy_mode":"training_off","private_note":"do not send","codex_reset_credit_snapshot":{"available_count":1,"credits":[{"expires_at":"2099-01-01T00:00:00Z","code":"no-credit-code"}]}}}]}`
			} else {
				data = `{"total":2,"items":[{"id":21,"name":"two","platform":"anthropic","type":"oauth","parent_plan_type":"team","parent_privacy_mode":"privacy_set"}]}`
			}
		case "/api/v1/admin/accounts/10/usage", "/api/v1/admin/accounts/21/usage":
			if usageDown.Load() && strings.Contains(r.URL.Path, "10/") {
				w.WriteHeader(502)
				return
			}
			if r.URL.Query().Get("force") != "false" {
				t.Error("unexpected forced request")
			}
			if strings.Contains(r.URL.Path, "21/") && r.URL.Query().Get("source") != "passive" {
				t.Error("Claude should be passive")
			}
			data = `{"seven_day":{"utilization":1,"remaining_seconds":100,"window_stats":{"requests":234,"tokens":16500000,"cost":18.6006,"user_cost":18.6,"secret":"never-return"}}}`
		default:
			t.Error("unexpected upstream route")
			w.WriteHeader(404)
			return
		}
		fmt.Fprintf(w, `{"code":0,"data":%s}`, data)
	}))
	defer upstream.Close()
	st := store{t.TempDir()}
	first, err := st.issue("reader", "10", false)
	if err != nil {
		t.Fatal(err)
	}
	second, err := st.issue("other", "21", false)
	if err != nil {
		t.Fatal(err)
	}
	b, _ := os.ReadFile(st.path("reader"))
	if strings.Contains(string(b), first) {
		t.Fatal("plaintext password stored")
	}
	f := newFeed(time.Minute)
	c := collector{base: upstream.URL, key: "admin-secret", client: upstream.Client(), feed: f}
	c.collect(context.Background())
	s := &service{store: st, feed: f, slots: make(chan struct{}, 2)}
	api := httptest.NewServer(s.routes())
	defer api.Close()
	request := func(method, path, token, body string, code int) string {
		t.Helper()
		req, _ := http.NewRequest(method, api.URL+"/api/v1/viewer/"+path, strings.NewReader(body))
		if token != "" {
			req.Header.Set("Authorization", "Bearer "+token)
		}
		res, err := api.Client().Do(req)
		if err != nil {
			t.Fatal(err)
		}
		defer res.Body.Close()
		b, _ := io.ReadAll(res.Body)
		if res.StatusCode != code {
			t.Fatalf("%s: expected %d got %d", path, code, res.StatusCode)
		}
		return string(b)
	}
	login := func(name, password string) string {
		b := request("POST", "login", "", fmt.Sprintf(`{"username":%q,"password":%q}`, name, password), 200)
		var v struct{ Token string }
		if json.Unmarshal([]byte(b), &v) != nil || v.Token == "" {
			t.Fatal("missing token")
		}
		return v.Token
	}
	request("GET", "snapshot", "", "", 401)
	request("POST", "login", "", `{"username":"reader","password":"invalid"}`, 401)
	one, two := login("reader", first), login("other", second)
	read := func(token string) snapshot {
		t.Helper()
		raw := request("GET", "snapshot", token, "", 200)
		for _, secret := range []string{"admin-secret", "credentials", "upstream-secret", "never-return", "do not send", "no-credit-code", token} {
			if strings.Contains(raw, secret) {
				t.Fatal("confidential data in snapshot")
			}
		}
		var got snapshot
		if json.Unmarshal([]byte(raw), &got) != nil || len(got.Accounts) != 1 {
			t.Fatal("incorrect scope")
		}
		return got
	}
	a, b2 := read(one), read(two)
	x := a.Accounts[0]
	if x.ID != 10 || x.Plan != "prolite" || x.Privacy != "training_off" || x.Credits.Count != 1 || x.Credits.Nearest == 0 || x.Seven.Stats.Tokens != 16500000 || *x.Seven.Stats.Cost != 18.6006 || x.Seven.Reset == "" || x.Seven.Remaining != nil {
		t.Fatal("snapshot mapping")
	}
	if b2.Accounts[0].ID != 21 || b2.Accounts[0].Plan != "team" || a.Revision != b2.Revision {
		t.Fatal("wrong scope or revision")
	}
	if read(one).Accounts[0].Seven.Reset != x.Seven.Reset || calls.Load() != 4 {
		t.Fatal("read triggered upstream collection")
	}
	request("POST", "snapshot", one, "", 405)
	usageDown.Store(true)
	c.collect(context.Background())
	if v := read(one).Accounts[0]; v.UsageError == "" || v.Seven.Reset != x.Seven.Reset {
		t.Fatal("partial outage lost last good usage")
	}
	outage.Store(true)
	before := read(one)
	c.collect(context.Background())
	if v := read(one); !v.Stale || v.Updated != before.Updated || v.Revision == before.Revision {
		t.Fatal("stale snapshot freshness")
	}
	request("POST", "logout", one, "", 200)
	request("GET", "snapshot", one, "", 401)
	if _, err := st.issue("other", "all", true); err != nil {
		t.Fatal(err)
	}
	request("GET", "snapshot", two, "", 401)
}

func TestWaitDuringRevocation(t *testing.T) {
	st := store{t.TempDir()}
	password, err := st.issue("viewer", "all", false)
	if err != nil {
		t.Fatal(err)
	}
	token, err := st.login("viewer", password)
	if err != nil {
		t.Fatal(err)
	}
	f := newFeed(time.Minute)
	s := &service{store: st, feed: f}
	before, _ := f.read()
	req := httptest.NewRequest("GET", "/api/v1/viewer/snapshot?after="+before.Revision, nil)
	req.Header.Set("Authorization", "Bearer "+token)
	rec := httptest.NewRecorder()
	done := make(chan struct{})
	go func() { s.snapshot(rec, req); close(done) }()
	select {
	case <-done:
		t.Fatal("wait returned before a change")
	case <-time.After(50 * time.Millisecond):
	}
	if err := os.Remove(st.path("viewer")); err != nil {
		t.Fatal(err)
	}
	f.publish(snapshot{Accounts: []account{{fields: fields{ID: 1, Name: "restricted"}}}})
	select {
	case <-done:
	case <-time.After(time.Second):
		t.Fatal("subscriber not notified")
	}
	if rec.Code != 401 || strings.Contains(rec.Body.String(), "restricted") {
		t.Fatal("revoked viewer got new data")
	}
}
