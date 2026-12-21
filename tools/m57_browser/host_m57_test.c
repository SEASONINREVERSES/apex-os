/* ============================================================================
 * Apex OS Milestone 57 — Host Unit Tests for URL, HTTP/1.1 & HTML/DOM Parser
 * ============================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apps/browser/html_parser.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "[FAIL] %s (line %d)\n", msg, __LINE__); g_fail++; } \
} while (0)

int main(void) {
    /* 1. URL parsing */
    APEX_PARSED_URL pu;
    CHECK(apex_url_parse("http://10.0.2.2:18057/index.html", &pu) == 1, "Parse HTTP URL with port & path");
    CHECK(strcmp(pu.Scheme, "http") == 0, "Scheme == http");
    CHECK(strcmp(pu.Host, "10.0.2.2") == 0, "Host == 10.0.2.2");
    CHECK(pu.Port == 18057U, "Port == 18057");
    CHECK(strcmp(pu.Path, "/index.html") == 0, "Path == /index.html");

    CHECK(apex_url_parse("https://example.org", &pu) == 1, "Parse HTTPS default port/path");
    CHECK(strcmp(pu.Scheme, "https") == 0, "Scheme == https");
    CHECK(pu.Port == 443U, "Default HTTPS port == 443");
    CHECK(strcmp(pu.Path, "/") == 0, "Default path == /");
    CHECK(apex_url_parse("ftp://bad.host/", &pu) == 0, "Unsupported scheme rejected");

    /* 2. HTTP/1.1 response parsing */
    const char *raw_http =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html\r\n"
        "Connection: close\r\n"
        "\r\n"
        "<html><head><title>Apex OS Web Portal</title></head>"
        "<body><h1>Welcome to Apex OS</h1>"
        "<p>Visit <a href=\"/docs\">Docs</a> and <a href='https://mozilla.org/MPL/2.0/'>MPL</a>.</p>"
        "</body></html>";

    APEX_HTTP_RESPONSE resp;
    CHECK(apex_http_parse_response(raw_http, strlen(raw_http), &resp) == 1, "Parse HTTP/1.1 200 response");
    CHECK(resp.StatusCode == 200, "HTTP status == 200");
    CHECK(resp.Body != NULL && resp.BodyLen > 40U, "HTTP body extracted");

    /* 3. HTML/DOM parsing */
    APEX_HTML_DOC doc;
    apex_html_parse(resp.Body, resp.BodyLen, &doc);
    CHECK(strcmp(doc.Title, "Apex OS Web Portal") == 0, "HTML <title> extracted");
    CHECK(doc.LinkCount == 2U, "Extracted 2 <a href> links");
    CHECK(strcmp(doc.Links[0], "/docs") == 0, "Link 0 == /docs");
    CHECK(strcmp(doc.Links[1], "https://mozilla.org/MPL/2.0/") == 0, "Link 1 == MPL-2.0 URL");
    CHECK(strstr(doc.Text, "Welcome to Apex OS") != NULL, "Visible body text extracted");

    printf("[HOST M57 BROWSER] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
