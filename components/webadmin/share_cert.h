// The certificate of the Share hearts page. It is made by us, so a phone asks once whether to trust it. The key is in this public repository, so it only
// gives the page an encrypted address, a phone that did not see the warning has no proof of who it talks to.
static const char SHARE_CERT_PEM[] =
"-----BEGIN CERTIFICATE-----\n"
"MIIBZzCCAQ2gAwIBAgIUeJ0vHQtvhInPvRjv2w4Ri2Ny9S8wCgYIKoZIzj0EAwIw\n"
"GzEZMBcGA1UEAwwQd296bG9sIGN5YmVyZGVjazAeFw0yNjEwMjkyMTAxNDBaFw0z\n"
"NjExMjUyMTAxNDBaMBsxGTAXBgNVBAMMEHdvemxvbCBjeWJlcmRlY2swWTATBgcq\n"
"hkjOPQIBBggqhkjOPQMBBwNCAARppIrW0IJ0gKErep7AhJ0uxoP0lWSZd5cjAing\n"
"8LLsj1PiftLEp7+wFhTm3vI0WLgU2b/KN6EqgG+CUR8BU/7Ioy8wLTAdBgNVHREE\n"
"FjAUhwTAqAQBggx3b3psb2wubG9jYWwwDAYDVR0TAQH/BAIwADAKBggqhkjOPQQD\n"
"AgNIADBFAiA9Ow4OPl2xpuP6D+5oU7z2w+egU4teSJowLQhSG7FthwIhAO7QLicB\n"
"k7fq18NwM9IE2kLeRd/h5qrW9H8FdDsdJrKV\n"
"-----END CERTIFICATE-----\n";
static const char SHARE_KEY_PEM[] =
"-----BEGIN EC PRIVATE KEY-----\n"
"MHcCAQEEIOkY30Ono1gKz2FIIhBc4k8KugRBc74rMM0wIlKhreBXoAoGCCqGSM49\n"
"AwEHoUQDQgAEaaSK1tCCdIChK3qewISdLsaD9JVkmXeXIwIp4PCy7I9T4n7SxKe/\n"
"sBYU5t7yNFi4FNm/yjehKoBvglEfAVP+yA==\n"
"-----END EC PRIVATE KEY-----\n";
