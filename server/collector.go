package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net/http"
	"strconv"
	"strings"
	"sync"
	"time"
)

// Only explicitly selected fields cross the service boundary.
type stats struct {
	Requests int64    `json:"requests"`
	Tokens   int64    `json:"tokens"`
	Cost     *float64 `json:"cost,omitempty"`
	UserCost *float64 `json:"user_cost,omitempty"`
}
type window struct {
	Used      *float64 `json:"utilization"`
	Reset     string   `json:"resets_at,omitempty"`
	Remaining *int     `json:"remaining_seconds,omitempty"`
	Stats     *stats   `json:"window_stats,omitempty"`
}

func (w *window) normalize(at time.Time) *window {
	if w == nil || w.Used == nil || *w.Used < 0 {
		return nil
	}
	if _, err := time.Parse(time.RFC3339Nano, w.Reset); err != nil {
		w.Reset = ""
		if w.Remaining != nil && *w.Remaining >= 0 && *w.Remaining <= 366*86400 {
			w.Reset = at.Add(time.Duration(*w.Remaining) * time.Second).UTC().Format(time.RFC3339Nano)
		}
	}
	w.Remaining = nil
	return w
}

type credits struct {
	Count   *int `json:"available_count"`
	Entries []struct {
		Expires string `json:"expires_at"`
	} `json:"credits"`
}
type creditInfo struct {
	Count   int   `json:"available"`
	Nearest int64 `json:"nearestExpiresAt,omitempty"`
}

func (c credits) summary(at time.Time) *creditInfo {
	if c.Count == nil || *c.Count < 0 {
		return nil
	}
	v := creditInfo{Count: *c.Count}
	for _, e := range c.Entries {
		t, err := time.Parse(time.RFC3339Nano, e.Expires)
		if err == nil && v.Count > 0 && t.After(at) && (v.Nearest == 0 || t.UnixMilli() < v.Nearest) {
			v.Nearest = t.UnixMilli()
		}
	}
	return &v
}

type fields struct {
	ID          int    `json:"id"`
	Name        string `json:"name"`
	Platform    string `json:"platform"`
	Type        string `json:"type"`
	Status      string `json:"status"`
	Concurrency *int   `json:"concurrency"`
	Current     *int   `json:"current_concurrency"`
}
type account struct {
	fields
	Plan        string      `json:"plan_type"`
	Privacy     string      `json:"privacy_mode"`
	Expires     string      `json:"subscription_expires_at"`
	Five        *window     `json:"five_hour"`
	Seven       *window     `json:"seven_day"`
	Credits     *creditInfo `json:"resetCredits"`
	UsageError  string      `json:"error,omitempty"`
	CreditError string      `json:"resetCreditsError,omitempty"`
}
type sourceAccount struct {
	fields
	ParentPlan    string `json:"parent_plan_type"`
	ParentPrivacy string `json:"parent_privacy_mode"`
	ParentExpires string `json:"parent_subscription_expires_at"`
	Credentials   struct {
		Plan    string `json:"plan_type"`
		Expires string `json:"subscription_expires_at"`
	} `json:"credentials"`
	Extra struct {
		Privacy string  `json:"privacy_mode"`
		Credits credits `json:"codex_reset_credit_snapshot"`
	} `json:"extra"`
}
type snapshot struct {
	Revision string    `json:"revision"`
	Updated  int64     `json:"updatedAt"`
	Interval int       `json:"intervalSeconds"`
	Stale    bool      `json:"stale"`
	Accounts []account `json:"accounts"`
}
type feed struct {
	mu      sync.Mutex
	current snapshot
	changes chan struct{}
}

func newFeed(interval time.Duration) *feed {
	return &feed{current: snapshot{Interval: int(interval.Seconds()), Revision: randomToken(), Stale: true}, changes: make(chan struct{})}
}
func (f *feed) read() (snapshot, <-chan struct{}) {
	f.mu.Lock()
	defer f.mu.Unlock()
	return f.current, f.changes
}
func (f *feed) publish(s snapshot) {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.current = s
	f.notifyLocked()
}
func (f *feed) permissionsChanged() {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.notifyLocked()
}
func (f *feed) notifyLocked() {
	f.current.Revision = randomToken()
	close(f.changes)
	f.changes = make(chan struct{})
}

type collector struct {
	base, key string
	client    *http.Client
	feed      *feed
	retry     time.Time
}

func (c *collector) get(ctx context.Context, path string, target any) error {
	if time.Now().Before(c.retry) {
		return errors.New("upstream backoff")
	}
	req, err := http.NewRequestWithContext(ctx, "GET", c.base+"/api/v1/admin/"+path, nil)
	if err != nil {
		return errors.New("invalid upstream address")
	}
	req.Header.Set("x-api-key", c.key)
	req.Header.Set("Accept", "application/json")
	res, err := c.client.Do(req)
	if err != nil {
		return errors.New("upstream connection failed")
	}
	defer res.Body.Close()
	if res.StatusCode == 429 {
		now := time.Now()
		c.retry = now.Add(time.Minute)
		if d, err := strconv.Atoi(res.Header.Get("Retry-After")); err == nil && d > 0 {
			c.retry = now.Add(time.Duration(min(d, 86400)) * time.Second)
		} else if t, err := http.ParseTime(res.Header.Get("Retry-After")); err == nil && t.After(now) {
			c.retry = t
		}
	}
	if res.StatusCode != 200 {
		return fmt.Errorf("upstream HTTP %d", res.StatusCode)
	}
	const limit = 8 << 20
	body, err := io.ReadAll(io.LimitReader(res.Body, limit+1))
	if err != nil || len(body) > limit {
		return errors.New("invalid upstream body")
	}
	var env struct {
		Code int
		Data json.RawMessage
	}
	if json.Unmarshal(body, &env) != nil || (env.Code != 0 && env.Code != 200) || string(env.Data) == "null" || json.Unmarshal(env.Data, target) != nil {
		return errors.New("invalid upstream data")
	}
	return nil
}
func (c *collector) accounts(ctx context.Context) ([]sourceAccount, error) {
	var list []sourceAccount
	seen := map[int]bool{}
	for page := 1; page <= 100; page++ {
		var p struct {
			Total *int
			Items []sourceAccount
		}
		if err := c.get(ctx, fmt.Sprintf("accounts?page=%d&page_size=100&lite=true", page), &p); err != nil {
			return nil, err
		}
		if p.Total == nil || *p.Total < 0 || p.Items == nil {
			return nil, errors.New("invalid account list")
		}
		for _, v := range p.Items {
			if v.ID <= 0 || seen[v.ID] || v.Name == "" {
				return nil, errors.New("invalid or duplicate account")
			}
			seen[v.ID] = true
			list = append(list, v)
		}
		if len(list) >= *p.Total {
			return list, nil
		}
		if len(p.Items) == 0 {
			break
		}
	}
	return nil, errors.New("incomplete account list")
}
func prefer(a, b string) string {
	if strings.TrimSpace(a) != "" {
		return strings.TrimSpace(a)
	}
	return b
}
func (c *collector) collect(ctx context.Context) {
	old, _ := c.feed.read()
	list, err := c.accounts(ctx)
	if err != nil {
		log.Printf("账号列表采集失败，保留上次快照: %v", err)
		old.Stale = true
		c.feed.publish(old)
		return
	}
	previous := map[int]account{}
	for _, a := range old.Accounts {
		previous[a.ID] = a
	}
	next := snapshot{Interval: old.Interval, Accounts: make([]account, 0, len(list))}
	successful := 0
	for _, raw := range list {
		if ctx.Err() != nil {
			return
		}
		a := account{fields: raw.fields, Plan: prefer(raw.Credentials.Plan, raw.ParentPlan), Expires: prefer(raw.Credentials.Expires, raw.ParentExpires), Privacy: prefer(raw.Extra.Privacy, raw.ParentPrivacy)}
		prev := previous[a.ID]
		if prev.Platform != a.Platform || prev.Type != a.Type || prev.Name != a.Name {
			prev = account{}
		}
		source := "active"
		if a.Platform == "anthropic" && (a.Type == "oauth" || a.Type == "setup-token") {
			source = "passive"
		}
		var usage struct {
			Five  *window `json:"five_hour"`
			Seven *window `json:"seven_day"`
			Error string  `json:"error"`
		}
		err := c.get(ctx, fmt.Sprintf("accounts/%d/usage?source=%s&force=false", a.ID, source), &usage)
		at := time.Now()
		a.Five, a.Seven = usage.Five.normalize(at), usage.Seven.normalize(at)
		if err != nil || usage.Error != "" || (a.Five == nil && a.Seven == nil) {
			a.Five, a.Seven = prev.Five, prev.Seven
			a.UsageError = "额度暂未更新"
			if a.Five != nil || a.Seven != nil {
				a.UsageError = "额度暂未更新，显示上次数据"
			}
		} else {
			successful++
		}
		if a.Platform == "openai" && a.Type == "oauth" {
			// The standalone quota endpoint also notifies sub2api's auto-reset scheduler.
			// Only consume the cached credit fields included in the account list.
			a.Credits = raw.Extra.Credits.summary(time.Now())
		}
		next.Accounts = append(next.Accounts, a)
	}
	next.Updated = time.Now().UnixMilli()
	if len(list) > 0 && successful == 0 {
		next.Stale = true
		next.Updated = old.Updated
	}
	c.feed.publish(next)
	log.Printf("本轮采集：额度成功 %d/%d", successful, len(list))
}
func (c *collector) run(ctx context.Context, interval time.Duration) {
	for ctx.Err() == nil {
		c.collect(ctx)
		delay := max(interval, time.Until(c.retry))
		select {
		case <-ctx.Done():
			return
		case <-time.After(delay):
		}
	}
}
