"""Reviewed, hash-guarded OpenSSL 4.1 compatibility for the independent client SDK only.

Upstream snippets: MongoDB, Inc., Apache-2.0; preserve the original SDK copyright header.
COPYING/THIRD_PARTY_NOTICES are retained under adapters/mongodb/licenses.
"""
import argparse
import hashlib
from pathlib import Path

RELATIVE_SOURCE = Path("src/libmongoc/src/mongoc/mongoc-openssl.c")
ORIGINAL_SHA256 = "d93bf82d8d1a723e15b3e8bc24e7d003fb4e4272a7ab1b17cfd057f5fcd9f96e"
PATCHED_SHA256 = "dc85b08cd9a7491f7131164f2c27ee5b34aba7fbba4e213d4a4e7aa56947e36c"
OLD_HOST = """   peer = SSL_get_peer_certificate(ssl);
   if (peer && (X509_check_host(peer, host, 0, 0, NULL) == 1 || X509_check_ip_asc(peer, host, 0) == 1)) {
      X509_free(peer);
      return true;
   }

   if (peer) {
      X509_free(peer);
   }
   return false;"""
NEW_HOST = """#if OPENSSL_VERSION_NUMBER >= 0x40100000L && !defined(LIBRESSL_VERSION_NUMBER)
   /* Axon SDK compatibility: validate the chain and reference identity through
    * OpenSSL's verification API. Never suppress deprecation warnings or skip TLS. */
   bool valid = false;
   X509_STORE_CTX *ctx = X509_STORE_CTX_new();
   struct in_addr addr;
   struct in6_addr addr6;
   peer = SSL_get_peer_certificate(ssl);
   if (peer && ctx &&
       X509_STORE_CTX_init(ctx, SSL_CTX_get_cert_store(SSL_get_SSL_CTX(ssl)), peer,
                           SSL_get_peer_cert_chain(ssl)) == 1 &&
       X509_STORE_CTX_set_default(ctx, "ssl_server") == 1) {
      X509_VERIFY_PARAM *param = X509_STORE_CTX_get0_param(ctx);
      if (X509_VERIFY_PARAM_set1(param, SSL_get0_param(ssl)) == 1) {
         X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
         int configured;
         if (inet_pton(AF_INET, host, &addr) == 1 || inet_pton(AF_INET6, host, &addr6) == 1) {
            configured = X509_VERIFY_PARAM_set1_ip_asc(param, host);
         } else {
            configured = X509_VERIFY_PARAM_set1_host(param, host, 0);
         }
         valid = configured == 1 && X509_verify_cert(ctx) == 1;
      }
   }
   X509_STORE_CTX_free(ctx);
   X509_free(peer);
   return valid;
#else
""" + OLD_HOST + "\n#endif"
OLD_LENGTH = "   return _mongoc_tlsfeature_has_status_request(ASN1_STRING_get0_data(ext_data), ASN1_STRING_length(ext_data));"
NEW_LENGTH = """#if OPENSSL_VERSION_NUMBER >= 0x40100000L && !defined(LIBRESSL_VERSION_NUMBER)
   const size_t length = ASN1_STRING_get_length(ext_data);
   if (length > INT_MAX) {
      return false;
   }
   return _mongoc_tlsfeature_has_status_request(ASN1_STRING_get0_data(ext_data), (int) length);
#else
""" + OLD_LENGTH + "\n#endif"


def transform(source):
    if source.count(OLD_HOST) != 1 or source.count(OLD_LENGTH) != 1:
        raise ValueError("MongoDB SDK patch anchors do not match the reviewed snapshot")
    return source.replace(OLD_HOST, NEW_HOST, 1).replace(OLD_LENGTH, NEW_LENGTH, 1)


def patch_client(source_root):
    target = Path(source_root) / RELATIVE_SOURCE
    original = target.read_bytes()
    checksum = hashlib.sha256(original).hexdigest()
    if checksum == PATCHED_SHA256:
        return False
    if checksum != ORIGINAL_SHA256:
        raise ValueError("MongoDB SDK source differs from pinned 2.5.8; refusing to modify it")
    patched = transform(original.decode("utf-8")).encode("utf-8")
    if hashlib.sha256(patched).hexdigest() != PATCHED_SHA256:
        raise ValueError("MongoDB SDK staged patch verification failed; source was not changed")
    temporary = target.with_name(target.name + ".axon.tmp")
    try:
        temporary.write_bytes(patched)
        temporary.replace(target)
    finally:
        temporary.unlink(missing_ok=True)
    return True


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", required=True)
    args = parser.parse_args()
    patch_client(args.source)
    print("PASS MongoDB client OpenSSL 4.1 compatibility patch")
