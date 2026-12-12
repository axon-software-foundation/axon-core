# MongoDB C driver 2.5.8 / OpenSSL 4.1 compatibility

The original SDK builds with OpenSSL 3.x but calls APIs deprecated by OpenSSL 4.1. With warnings
as errors, X509_check_host, X509_check_ip_asc and ASN1_STRING_length stop compilation. This is
an SDK source compatibility fix, not a core runtime, database format or server modification.

The explicit prerequisite downloader verifies the original archive SHA256 and applies
`tests/patch_mongodb_client.py` before the separate client build. Existing failed builds can
apply that script directly and resume without deleting their build directories.

Only src/libmongoc/src/mongoc/mongoc-openssl.c changes:

- Original file SHA256: d93bf82d8d1a723e15b3e8bc24e7d003fb4e4272a7ab1b17cfd057f5fcd9f96e
- Patched file SHA256: dc85b08cd9a7491f7131164f2c27ee5b34aba7fbba4e213d4a4e7aa56947e36c

For OpenSSL >=4.1, a verification context uses the TLS connection's certificate store, peer
chain and verification parameters. It explicitly sets the requested DNS name or IP reference
and requires X509_verify_cert success. Allocation/configuration/verification failures return
false. No partial wildcard matching is enabled. The existing TLS handshake/OCSP checks remain.

The new ASN1_STRING_get_length result is checked against INT_MAX before passing its length to
the existing int-based DER/TLS-feature parser. Earlier OpenSSL versions retain their original
code paths. No deprecation-warning suppression, disabled warning errors, downgraded dependency
or disabled certificate/hostname verification is used.

The patch verifies original and staged bytes before an atomic replacement. Reapplying it is a
no-op; unknown, partial or altered source fails without changing the file. The upstream copyright
header and COPYING/THIRD_PARTY_NOTICES remain intact. The independent archive retains this note.
`tests/test_mongodb_client_patch.py` uses the actual pinned archive to check those source guards.

Real MongoDB fixtures cover trusted and untrusted CA, incorrect hostname, and successful DNS/IP
identities. These fixtures are separate from source-guard tests. No fake certificate acceptance
or fake database result is introduced to make the SDK compile.

Primary references:
- https://docs.openssl.org/master/man3/X509_check_host/
- https://docs.openssl.org/master/man3/X509_STORE_CTX_new/
- https://docs.openssl.org/master/man3/ASN1_STRING_length/
