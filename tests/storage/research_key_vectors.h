/* PH04-DISC-I02: the canonical source key vectors (RS-I), shared by test_storage_research (real build) and
 * test_storage_research_key (BOTH configurations), so the stub build is held to the very same keys and refusals.
 * Rules: INTERFACE_DELTA.md section 3 (PH04-DISC-INT01 C-2). Include once, inside a function. */
    /* PH04-DISC-INT01 C-2: only established equivalences merge (INTERFACE_DELTA.md §3) */
    static const char *const v[][2] = {
        /* named platform: https, www. / m., share tags, fragment, one trailing slash */
        { "https://www.instagram.com/reel/ABC123/?igsh=xyz", "https://instagram.com/reel/ABC123" },
        { "http://instagram.com/reel/ABC123", "https://instagram.com/reel/ABC123" },
        { "HTTPS://WWW.Instagram.COM/reel/ABC123/#comments", "https://instagram.com/reel/ABC123" },
        { "https://m.youtube.com/watch?v=Q1&si=abc", "https://youtube.com/watch?v=Q1" },
        { "https://youtu.be/Q1?si=abc", "https://youtu.be/Q1" },
        /* any host: RFC 3986 + universal campaign tags only */
        { "  https://m.example-news.ir:443/a/b/?utm_source=x&id=7&fbclid=q  ", "https://m.example-news.ir/a/b/?id=7" },
        { "https://example.com/", "https://example.com/" },
        { "https://example.com", "https://example.com/" },
        { "https://example.com/p%c3%a9", "https://example.com/p%C3%A9" },
        { "https://example.com:8080/x", "https://example.com:8080/x" },
        { "https://example.com/\xd8\xb3\xd9\x81\xd8\xb1", "https://example.com/\xd8\xb3\xd9\x81\xd8\xb1" },   /* IRI path kept verbatim */
        { "https://example.com/x?b=2&a=1", "https://example.com/x?b=2&a=1" },                              /* order kept */
        { "https://site.ir/#/post/1", "https://site.ir/#/post/1" },                                        /* hash route kept */
        { "https://site.ir/page#:~:text=hello", "https://site.ir/page" },                                  /* text directive */
        { "https://site.ir/page#", "https://site.ir/page" },
        { "https://example.com/x?si=keep", "https://example.com/x?si=keep" },                              /* si only where established */
        { "http://example.com:443/x", "http://example.com:443/x" },                                        /* other scheme's port kept */
        { "http://example.com:80/x", "http://example.com/x" },
        { "https://m.me/page", "https://m.me/page" },                                                      /* m. kept off-platform */
        { "https://www.example.com/x", "https://www.example.com/x" },                                      /* www. kept off-platform */
        { "https://[2001:DB8::1]:8443/x", "https://[2001:db8::1]:8443/x" },                                /* IPv6 literal */
    };
    /* pairs that must NOT share a key (C-2 false equivalences) */
    static const char *const apart[][2] = {
        { "https://site.ir/#/post/1", "https://site.ir/#/post/2" },
        { "http://example.com/x", "https://example.com/x" },
        { "http://h.ir:443/", "https://h.ir/" },
        { "https://m.me/", "https://me/" },
        { "https://example.com/a/", "https://example.com/a" },
        { "https://example.com/x?si=1", "https://example.com/x?si=2" },
    };
    static const char *const bad[] = { "", "   ", "ftp://example.com/x", "javascript:alert(1)", "https://user:pw@example.com/x",
                                       "https://exa mple.com", "https://", "https:///x", "example.com/x", "https://example.com:8a/x",
                                       "https://[2001:db8::1", "https://[zz::1]/", "https://[]/", NULL };
