/* PH04-AB-M1-QA01 (owner: E-QA) — Windows TLS negative/positive controls through the REAL desktop composition
 * (bbf_app + bb_online over the product's WinHTTP transport, revocation hard-fail unchanged) at the exact reviewed
 * source. Re-uses the E2E file's start_app() by inclusion (its own main is not run).
 * usage: qa_tls_probe <label>=<origin> ...      e.g. trusted=https://localhost:8443 revoked=https://localhost:8445
 * For every origin: sign in with credentials that do not exist and wait for the account state to settle.
 *   trusted   -> the request reaches the server over TLS: refused by the server (credentials), never by TLS
 *   any other -> refused before any server answer: state ERROR, never signed in
 * Prints "QA PASS|FAIL|INFO TLS-<label> ..." and the composition's last_error for each (F-M1-06 evidence). */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#endif
#define main qa_author_e2e_main_unused
#include "test_e2e_backend.c"
#undef main
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

int main(int argc, char **argv) {
    int i, fails = 0;
    char base[900];
    snprintf(base, sizeof base, "%s/qa-tls-%llx", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (unsigned long long)bbf_unix_ms());
    for (i = 1; i < argc; i++) {
        char label[64], root[1100];
        const char *eq = strchr(argv[i], '='), *origin;
        bbf_app *app;
        bbf_error e;
        int st = -1, trusted;
        double until;
        if (!eq) continue;
        snprintf(label, sizeof label, "%.*s", (int)(eq - argv[i]), argv[i]);
        origin = eq + 1;
        trusted = !strcmp(label, "trusted");
        snprintf(root, sizeof root, "%s-%s", base, label);
        app = start_app(root, origin);
        if (!app) { printf("QA FAIL TLS-%s app did not start\n", label); fails++; continue; }
        {
            const bbf_ui_context *c = bbf_app__context(app);
            memset(&e, 0, sizeof e);
            c->account_ops->sign_in(c->account_ops->user, "qa-nobody@example.test", "correct horse battery staple qa", &e);
            until = bbf_now() + 40;
            while (bbf_now() < until) {
                bb_online_pump(bbf_app__online(app));
                st = c->account_ops->state(c->account_ops->user);
                if (st == BBF_ACCT_ERROR || st == BBF_ACCT_SIGNED_OUT || st == BBF_ACCT_SIGNED_IN) break;
                bbf_sleep_ms(50);
            }
            {
                const char *le = bb_online_last_error(bbf_app__online(app));
                int server_answered = le && (strstr(le, "credentials") || strstr(le, "invalid") || strstr(le, "not_found"));
                printf("QA INFO TLS-%s origin %s -> account state %d, last_error '%s'\n", label, origin, st, le ? le : "");
                if (trusted) {
                    int ok = st != BBF_ACCT_SIGNED_IN && server_answered;
                    printf("QA %s TLS-%s the trusted server is reached over TLS (refused by the server, not by TLS)\n", ok ? "PASS" : "FAIL", label);
                    fails += !ok;
                } else {
                    int ok = st == BBF_ACCT_ERROR && !server_answered;
                    printf("QA %s TLS-%s refused at the TLS layer: never signed in, no server answer\n", ok ? "PASS" : "FAIL", label);
                    fails += !ok;
                }
            }
        }
        bbf_app_shutdown(app);
        bbf_rmtree(root);
    }
    printf("QA-SUMMARY tls fails=%d\n", fails);
    return fails ? 1 : 0;
}
