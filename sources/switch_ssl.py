# RENPY_SWITCH_SSL: installed by repack_lib.sh as lib/ssl.py (the stdlib module is
# kept as lib/_ssl_real.py).
#
# The Switch build of CPython has no _ssl (no OpenSSL), so the stdlib ssl.py fails
# at import -- and with it every game that bundles a library importing ssl at load
# time (e.g. socketio/engineio for Lovense support: ModuleNotFoundError at init).
# When _ssl exists the real module is used unchanged. Without it this stand-in
# imports cleanly, so such games start; anything that actually tries TLS gets an
# SSLError (as it would on a device without a network stack for it).

import sys as _sys

try:
    import _ssl  # noqa: F401
except ImportError:
    _have_ssl = False
else:
    _have_ssl = True

if _have_ssl:
    import _ssl_real as _real
    _real.__name__ = __name__
    _sys.modules[__name__] = _real

else:
    import enum as _enum
    import os as _os
    import socket as _socket
    from collections import namedtuple as _namedtuple

    _UNAVAILABLE = "SSL/TLS is not available on the Switch build of Ren'Py"

    OPENSSL_VERSION = "none (Switch build without OpenSSL)"
    OPENSSL_VERSION_INFO = (0, 0, 0, 0, 0)
    OPENSSL_VERSION_NUMBER = 0
    HAS_SNI = False
    HAS_ALPN = False
    HAS_NPN = False
    HAS_ECDH = False
    HAS_TLSv1 = HAS_TLSv1_1 = HAS_TLSv1_2 = HAS_TLSv1_3 = False
    HAS_SSLv2 = HAS_SSLv3 = False
    HAS_NEVER_CHECK_COMMON_NAME = False
    CHANNEL_BINDING_TYPES = []

    class SSLError(OSError):
        pass

    class SSLZeroReturnError(SSLError):
        pass

    class SSLWantReadError(SSLError):
        pass

    class SSLWantWriteError(SSLError):
        pass

    class SSLSyscallError(SSLError):
        pass

    class SSLEOFError(SSLError):
        pass

    class SSLCertVerificationError(SSLError, ValueError):
        pass

    CertificateError = SSLCertVerificationError

    class VerifyMode(_enum.IntEnum):
        CERT_NONE = 0
        CERT_OPTIONAL = 1
        CERT_REQUIRED = 2

    CERT_NONE = VerifyMode.CERT_NONE
    CERT_OPTIONAL = VerifyMode.CERT_OPTIONAL
    CERT_REQUIRED = VerifyMode.CERT_REQUIRED

    class VerifyFlags(_enum.IntFlag):
        VERIFY_DEFAULT = 0
        VERIFY_CRL_CHECK_LEAF = 4
        VERIFY_CRL_CHECK_CHAIN = 12
        VERIFY_X509_STRICT = 32
        VERIFY_X509_TRUSTED_FIRST = 32768
        VERIFY_X509_PARTIAL_CHAIN = 524288
        VERIFY_ALLOW_PROXY_CERTS = 64

    globals().update(VerifyFlags.__members__)

    class _SSLMethod(_enum.IntEnum):
        PROTOCOL_SSLv23 = 2
        PROTOCOL_TLS_CLIENT = 16
        PROTOCOL_TLS_SERVER = 17
        PROTOCOL_TLSv1 = 3
        PROTOCOL_TLSv1_1 = 4
        PROTOCOL_TLSv1_2 = 5

    PROTOCOL_TLS = PROTOCOL_SSLv23 = _SSLMethod.PROTOCOL_SSLv23
    PROTOCOL_TLS_CLIENT = _SSLMethod.PROTOCOL_TLS_CLIENT
    PROTOCOL_TLS_SERVER = _SSLMethod.PROTOCOL_TLS_SERVER
    PROTOCOL_TLSv1 = _SSLMethod.PROTOCOL_TLSv1
    PROTOCOL_TLSv1_1 = _SSLMethod.PROTOCOL_TLSv1_1
    PROTOCOL_TLSv1_2 = _SSLMethod.PROTOCOL_TLSv1_2

    class Options(_enum.IntFlag):
        OP_ALL = 0x80000054
        OP_NO_SSLv2 = 0
        OP_NO_SSLv3 = 0x2000000
        OP_NO_TLSv1 = 0x4000000
        OP_NO_TLSv1_1 = 0x10000000
        OP_NO_TLSv1_2 = 0x8000000
        OP_NO_TLSv1_3 = 0x20000000
        OP_NO_COMPRESSION = 0x20000
        OP_CIPHER_SERVER_PREFERENCE = 0x400000
        OP_SINGLE_DH_USE = 0
        OP_SINGLE_ECDH_USE = 0
        OP_NO_TICKET = 0x4000
        OP_NO_RENEGOTIATION = 0x40000000
        OP_ENABLE_MIDDLEBOX_COMPAT = 0x100000
        OP_IGNORE_UNEXPECTED_EOF = 0x80

    globals().update(Options.__members__)

    class TLSVersion(_enum.IntEnum):
        MINIMUM_SUPPORTED = -2
        MAXIMUM_SUPPORTED = -1
        SSLv3 = 0x0300
        TLSv1 = 0x0301
        TLSv1_1 = 0x0302
        TLSv1_2 = 0x0303
        TLSv1_3 = 0x0304

    class AlertDescription(_enum.IntEnum):
        ALERT_DESCRIPTION_HANDSHAKE_FAILURE = 40
        ALERT_DESCRIPTION_INTERNAL_ERROR = 80

    class _ASN1Object(_namedtuple("_ASN1Object", "nid shortname longname oid")):
        pass

    class Purpose(_ASN1Object, _enum.Enum):
        SERVER_AUTH = (129, "serverAuth", "TLS Web Server Authentication", "1.3.6.1.5.5.7.3.1")
        CLIENT_AUTH = (130, "clientAuth", "TLS Web Client Authentication", "1.3.6.1.5.5.7.3.2")

    DefaultVerifyPaths = _namedtuple("DefaultVerifyPaths",
        "cafile capath openssl_cafile_env openssl_cafile openssl_capath_env openssl_capath")

    def get_default_verify_paths():
        return DefaultVerifyPaths(None, None, "SSL_CERT_FILE", "", "SSL_CERT_DIR", "")

    class SSLContext(object):
        """ Configurable like the real one; wrapping a socket raises SSLError. """

        sslsocket_class = None
        sslobject_class = None

        def __init__(self, protocol=PROTOCOL_TLS_CLIENT, *args, **kwargs):
            self.protocol = protocol
            self.verify_mode = CERT_REQUIRED if protocol == PROTOCOL_TLS_CLIENT else CERT_NONE
            self.check_hostname = protocol == PROTOCOL_TLS_CLIENT
            self.options = Options.OP_ALL
            self.verify_flags = VerifyFlags.VERIFY_DEFAULT
            self.minimum_version = TLSVersion.MINIMUM_SUPPORTED
            self.maximum_version = TLSVersion.MAXIMUM_SUPPORTED
            self.post_handshake_auth = False
            self.keylog_filename = None
            self.hostname_checks_common_name = False
            self.sni_callback = None
            self.security_level = 0

        def load_default_certs(self, purpose=Purpose.SERVER_AUTH):
            pass

        def load_verify_locations(self, cafile=None, capath=None, cadata=None):
            pass

        def load_cert_chain(self, certfile, keyfile=None, password=None):
            pass

        def set_default_verify_paths(self):
            pass

        def set_ciphers(self, ciphers):
            pass

        def set_alpn_protocols(self, protocols):
            pass

        def set_npn_protocols(self, protocols):
            pass

        def set_ecdh_curve(self, name):
            pass

        def set_servername_callback(self, callback):
            self.sni_callback = callback

        def get_ciphers(self):
            return []

        def get_ca_certs(self, binary_form=False):
            return []

        def cert_store_stats(self):
            return {"x509": 0, "crl": 0, "x509_ca": 0}

        def session_stats(self):
            return {}

        def wrap_socket(self, sock, *args, **kwargs):
            raise SSLError(_UNAVAILABLE)

        def wrap_bio(self, *args, **kwargs):
            raise SSLError(_UNAVAILABLE)

    class SSLSocket(_socket.socket):
        def __init__(self, *args, **kwargs):
            raise SSLError(_UNAVAILABLE)

    class SSLObject(object):
        def __init__(self, *args, **kwargs):
            raise SSLError(_UNAVAILABLE)

    class MemoryBIO(object):
        def __init__(self, *args, **kwargs):
            raise SSLError(_UNAVAILABLE)

    class SSLSession(object):
        pass

    SSLContext.sslsocket_class = SSLSocket
    SSLContext.sslobject_class = SSLObject

    def create_default_context(purpose=Purpose.SERVER_AUTH, *, cafile=None, capath=None, cadata=None):
        return SSLContext(PROTOCOL_TLS_CLIENT if purpose == Purpose.SERVER_AUTH else PROTOCOL_TLS_SERVER)

    def _create_unverified_context(protocol=None, *, cert_reqs=CERT_NONE, check_hostname=False,
                                   purpose=Purpose.SERVER_AUTH, certfile=None, keyfile=None,
                                   cafile=None, capath=None, cadata=None):
        ctx = SSLContext(protocol if protocol is not None else PROTOCOL_TLS_CLIENT)
        ctx.check_hostname = check_hostname
        ctx.verify_mode = cert_reqs
        return ctx

    _create_default_https_context = create_default_context
    _create_stdlib_context = _create_unverified_context

    def wrap_socket(sock, *args, **kwargs):
        raise SSLError(_UNAVAILABLE)

    def match_hostname(cert, hostname):
        raise CertificateError(_UNAVAILABLE)

    def get_server_certificate(addr, *args, **kwargs):
        raise SSLError(_UNAVAILABLE)

    def cert_time_to_seconds(cert_time):
        import time
        import calendar
        return calendar.timegm(time.strptime(cert_time, "%b %d %H:%M:%S %Y GMT"))

    PEM_HEADER = "-----BEGIN CERTIFICATE-----"
    PEM_FOOTER = "-----END CERTIFICATE-----"

    def DER_cert_to_PEM_cert(der_cert_bytes):
        import base64
        import textwrap
        f = str(base64.standard_b64encode(der_cert_bytes), "ASCII", "strict")
        return PEM_HEADER + "\n" + textwrap.fill(f, 64) + "\n" + PEM_FOOTER + "\n"

    def PEM_cert_to_DER_cert(pem_cert_string):
        import base64
        d = pem_cert_string.strip()[len(PEM_HEADER):-len(PEM_FOOTER)]
        return base64.decodebytes(d.encode("ASCII", "strict"))

    def RAND_status():
        return True

    def RAND_bytes(n):
        return _os.urandom(n)

    def RAND_add(string, entropy):
        pass

    socket_error = OSError
