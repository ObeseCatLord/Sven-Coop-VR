package main

import (
	"bytes"
	"io"
	"net/http"
	"testing"
)

func TestVersionOrder(t *testing.T) {
	order := []string{"0.1.0-preview.2", "v0.1.0-preview.10", "0.1.0", "v0.1.1-preview.1", "v1.0.0"}
	for i, a := range order {
		for j, b := range order {
			if newer(a, b) != (i > j) {
				t.Fatalf("invalid order %s %s", a, b)
			}
		}
	}
	if newer("v2.0.0/other", "1.0.0") {
		t.Fatal("accepted malformed tag")
	}
}

type transport func(*http.Request) (*http.Response, error)

func (f transport) RoundTrip(r *http.Request) (*http.Response, error) { return f(r) }
func mockRelease(t *testing.T, data []byte) {
	t.Helper()
	prev := client
	t.Cleanup(func() { client = prev })
	client = &http.Client{Transport: transport(func(r *http.Request) (*http.Response, error) {
		if r.URL.Host != "github.com" && r.URL.Host != "api.github.com" {
			t.Fatal("incorrect release host")
		}
		return &http.Response{StatusCode: 200, Body: io.NopCloser(bytes.NewReader(data))}, nil
	})}
}
func TestLatestPreview(t *testing.T) {
	old := version
	defer func() { version = old }()
	version = "0.1.0-preview.3"
	mockRelease(t, []byte(`[{"tag_name":"v1.0.0","draft":true},{"tag_name":"v0.1.0-preview.10"},{"tag_name":"v0.1.0-preview.5"}]`))
	got, err := latest()
	if err != nil || got.Tag != "v0.1.0-preview.10" {
		t.Fatalf("%v %v", got, err)
	}
}
func TestVerifyAsset(t *testing.T) {
	data := []byte("client")
	mockRelease(t, data)
	r := release{Tag: "v1.0.0", Assets: []asset{{"test", "sha256:" + digest(data), int64(len(data))}}}
	if _, err := r.download("test"); err != nil {
		t.Fatal(err)
	}
	r.Assets[0].Digest = "sha256:" + digest(nil)
	if _, err := r.download("test"); err == nil {
		t.Fatal("accepted incorrect digest")
	}
	if _, err := r.download("other"); err == nil {
		t.Fatal("accepted missing asset")
	}
}
