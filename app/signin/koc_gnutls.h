/* Made by make-gnutls.py from the app's libgnutls.prx: each function's distance from the module's start. */
#include <stdint.h>
enum { KOC_GNUTLS_NAMED = 14 };      /* of these, how many the module's own table names */
static const struct { const char *name; uint32_t at; } koc_gnutls[] = {
    { "gnutls_global_init", 0x31430 },
    { "gnutls_certificate_allocate_credentials", 0x2a730 },
    { "gnutls_certificate_set_x509_trust_mem", 0x3c4e0 },
    { "gnutls_init", 0x39130 },
    { "gnutls_deinit", 0x39710 },
    { "gnutls_priority_set_direct", 0x1caa0 },
    { "gnutls_credentials_set", 0x25020 },
    { "gnutls_server_name_set", 0xc2c20 },
    { "gnutls_transport_set_ptr", 0x390 },
    { "gnutls_transport_set_push_function", 0x4b0c0 },
    { "gnutls_transport_set_pull_function", 0x4b0a0 },
    { "gnutls_transport_set_errno", 0x4b090 },
    { "gnutls_handshake", 0x10e90 },
    { "gnutls_certificate_verify_peers3", 0x4df50 },
    { "gnutls_error_is_fatal", 0x16360 },
    { "gnutls_record_send", 0x37e0 },
    { "gnutls_record_recv", 0x42d0 },
    { "gnutls_bye", 0x430 },
};
