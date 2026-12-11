/* Blackbug.IRC at-rest encryption (fork of HexChat).
 *
 * Two independent uses of the same AES-256-GCM core:
 *
 *  1. History log encryption  (marker "@E@") — key from the BLACKBUG_LOG_KEY
 *     environment variable via PBKDF2. Unchanged legacy behaviour.
 *
 *  2. Credential vault        (marker "@V@") — the Neo approach: the key is
 *     derived with Argon2id from the APP-LOCK password at unlock time and kept
 *     in memory only. Used to encrypt saved server/ZNC passwords in
 *     servlist.conf so they are no longer stored in plaintext. With no app
 *     lock (or no OpenSSL) the vault is simply off and secrets stay plaintext,
 *     exactly like upstream — fully backward compatible both ways.
 */

#include "config.h"

#include <string.h>
#include <glib.h>

#include "blackbug-crypt.h"

#ifndef USE_OPENSSL

/* No TLS/OpenSSL in this build: encryption is simply unavailable. */
gboolean blackbug_crypt_enabled (void) { return FALSE; }
char *blackbug_encrypt (const char *plain) { (void) plain; return NULL; }
char *blackbug_decrypt (const char *token) { (void) token; return NULL; }

gboolean blackbug_vault_ready (void) { return FALSE; }
gboolean blackbug_vault_is_token (const char *s) { (void) s; return FALSE; }
void blackbug_vault_unlock (const char *password, const unsigned char *salt, int salt_len)
{ (void) password; (void) salt; (void) salt_len; }
void blackbug_vault_lock (void) {}
/* Passthrough so callers never lose data when the vault is off. */
char *blackbug_vault_encrypt (const char *plain)
{ return plain ? g_strdup (plain) : NULL; }
char *blackbug_vault_decrypt (const char *stored)
{ return stored ? g_strdup (stored) : NULL; }

#else

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/kdf.h>
#include <openssl/params.h>

#define CC_MARKER     "@E@"	/* history token tag */
#define CC_MARKER_LEN 3
#define CV_MARKER     "@V@"	/* vault (credential) token tag */
#define CV_MARKER_LEN 3
#define CC_NONCE      12	/* GCM standard nonce */
#define CC_TAG        16	/* GCM auth tag */
#define CC_SALT       "cloudirc.history.v1"	/* fixed app salt for the log KDF */
#define CC_ITERS      120000

/* Argon2id cost (matches Blackbug.IRC Neo's vault: t=2, m=64 MiB, p=2). */
#define AR_T_COST     2
#define AR_M_COST     (64 * 1024)	/* KiB */
#define AR_LANES      2

/* ---- history key (env-derived) ---- */
/* -1 = not yet probed, 0 = disabled, 1 = enabled */
static int cc_state = -1;
static unsigned char cc_key[32];

/* ---- vault key (app-lock-derived) ---- */
static gboolean vault_ok = FALSE;
static unsigned char vault_key[32];

static void
cc_init (void)
{
	const char *pass;

	if (cc_state != -1)
		return;
	cc_state = 0;

	pass = g_getenv ("BLACKBUG_LOG_KEY");
	if (!pass || !pass[0])
		return;

	/* PBKDF2-HMAC-SHA256 so a weak passphrase isn't used raw as the key */
	if (PKCS5_PBKDF2_HMAC (pass, (int) strlen (pass),
						   (const unsigned char *) CC_SALT, (int) strlen (CC_SALT),
						   CC_ITERS, EVP_sha256 (), sizeof cc_key, cc_key) == 1)
		cc_state = 1;
}

gboolean
blackbug_crypt_enabled (void)
{
	cc_init ();
	return cc_state == 1;
}

/* ---- AES-256-GCM core (key-parameterised) ---------------------------------
 * Token layout: <marker> + base64( nonce || ciphertext || tag ). */

static char *
gcm_encrypt (const unsigned char *key, const char *marker, const char *plain)
{
	EVP_CIPHER_CTX *ctx;
	unsigned char nonce[CC_NONCE], tag[CC_TAG];
	unsigned char *blob, *ct;
	int plen, len, ctlen, ok = 0;
	char *b64, *out = NULL;

	if (!plain)
		return NULL;

	plen = (int) strlen (plain);
	if (RAND_bytes (nonce, CC_NONCE) != 1)
		return NULL;

	ctx = EVP_CIPHER_CTX_new ();
	if (!ctx)
		return NULL;

	blob = g_malloc (CC_NONCE + plen + CC_TAG);
	memcpy (blob, nonce, CC_NONCE);
	ct = blob + CC_NONCE;

	if (EVP_EncryptInit_ex (ctx, EVP_aes_256_gcm (), NULL, NULL, NULL) == 1
		&& EVP_CIPHER_CTX_ctrl (ctx, EVP_CTRL_GCM_SET_IVLEN, CC_NONCE, NULL) == 1
		&& EVP_EncryptInit_ex (ctx, NULL, NULL, key, nonce) == 1
		&& EVP_EncryptUpdate (ctx, ct, &len, (const unsigned char *) plain, plen) == 1)
	{
		ctlen = len;
		if (EVP_EncryptFinal_ex (ctx, ct + len, &len) == 1)
		{
			ctlen += len;
			if (EVP_CIPHER_CTX_ctrl (ctx, EVP_CTRL_GCM_GET_TAG, CC_TAG, tag) == 1)
				ok = 1;
		}
	}
	EVP_CIPHER_CTX_free (ctx);

	if (ok)
	{
		memcpy (ct + ctlen, tag, CC_TAG);
		b64 = g_base64_encode (blob, CC_NONCE + ctlen + CC_TAG);
		out = g_strconcat (marker, b64, NULL);
		g_free (b64);
	}
	g_free (blob);
	return out;
}

static char *
gcm_decrypt (const unsigned char *key, const char *marker, int marker_len,
			 const char *token)
{
	EVP_CIPHER_CTX *ctx;
	guchar *blob;
	gsize blen;
	unsigned char *nonce, *ct, *tag, *pt;
	int ctlen, len;
	char *out = NULL;

	if (!token || strncmp (token, marker, marker_len) != 0)
		return NULL;

	blob = g_base64_decode (token + marker_len, &blen);
	if (!blob || blen < (gsize) (CC_NONCE + CC_TAG))
	{
		g_free (blob);
		return NULL;
	}

	nonce = blob;
	ct = blob + CC_NONCE;
	ctlen = (int) (blen - CC_NONCE - CC_TAG);
	tag = blob + CC_NONCE + ctlen;

	ctx = EVP_CIPHER_CTX_new ();
	if (!ctx)
	{
		g_free (blob);
		return NULL;
	}

	pt = g_malloc (ctlen + 1);

	if (EVP_DecryptInit_ex (ctx, EVP_aes_256_gcm (), NULL, NULL, NULL) == 1
		&& EVP_CIPHER_CTX_ctrl (ctx, EVP_CTRL_GCM_SET_IVLEN, CC_NONCE, NULL) == 1
		&& EVP_DecryptInit_ex (ctx, NULL, NULL, key, nonce) == 1
		&& EVP_DecryptUpdate (ctx, pt, &len, ct, ctlen) == 1)
	{
		int ptlen = len;
		if (EVP_CIPHER_CTX_ctrl (ctx, EVP_CTRL_GCM_SET_TAG, CC_TAG, tag) == 1
			&& EVP_DecryptFinal_ex (ctx, pt + len, &len) == 1)	/* verifies tag */
		{
			ptlen += len;
			pt[ptlen] = 0;
			out = g_strdup ((char *) pt);
		}
	}
	EVP_CIPHER_CTX_free (ctx);
	g_free (pt);
	g_free (blob);
	return out;
}

/* ---- history (env key) ---- */

char *
blackbug_encrypt (const char *plain)
{
	cc_init ();
	if (cc_state != 1)
		return NULL;
	return gcm_encrypt (cc_key, CC_MARKER, plain);
}

char *
blackbug_decrypt (const char *token)
{
	cc_init ();
	if (cc_state != 1)
		return NULL;
	return gcm_decrypt (cc_key, CC_MARKER, CC_MARKER_LEN, token);
}

/* ---- credential vault (app-lock key via Argon2id) ------------------------- */

/* Argon2id(password, salt) -> 32-byte key. Returns 1 on success. Falls back to
 * PBKDF2-HMAC-SHA256 if this OpenSSL has no Argon2 (so the vault still works,
 * just with a different KDF — the stored salt makes the two never collide). */
static int
derive_vault_key (const char *password, const unsigned char *salt, int salt_len,
				  unsigned char *out /* 32 */)
{
	EVP_KDF *kdf;
	EVP_KDF_CTX *kctx;
	OSSL_PARAM params[7], *p = params;
	guint32 t = AR_T_COST, m = AR_M_COST, lanes = AR_LANES, threads = 1;
	int ok = 0;

	kdf = EVP_KDF_fetch (NULL, "ARGON2ID", NULL);
	if (kdf)
	{
		kctx = EVP_KDF_CTX_new (kdf);
		EVP_KDF_free (kdf);
		if (kctx)
		{
			*p++ = OSSL_PARAM_construct_octet_string ("pass",
						(void *) password, strlen (password));
			*p++ = OSSL_PARAM_construct_octet_string ("salt",
						(void *) salt, (size_t) salt_len);
			*p++ = OSSL_PARAM_construct_uint32 ("iter", &t);
			*p++ = OSSL_PARAM_construct_uint32 ("memcost", &m);
			*p++ = OSSL_PARAM_construct_uint32 ("lanes", &lanes);
			*p++ = OSSL_PARAM_construct_uint32 ("threads", &threads);
			*p = OSSL_PARAM_construct_end ();
			if (EVP_KDF_derive (kctx, out, 32, params) == 1)
				ok = 1;
			EVP_KDF_CTX_free (kctx);
		}
	}

	if (!ok)
	{
		/* Fallback: strong PBKDF2 so the feature still protects secrets. */
		ok = PKCS5_PBKDF2_HMAC (password, (int) strlen (password),
								salt, salt_len, CC_ITERS, EVP_sha256 (), 32, out) == 1;
	}
	return ok;
}

void
blackbug_vault_unlock (const char *password, const unsigned char *salt, int salt_len)
{
	vault_ok = FALSE;
	if (!password || !*password || !salt || salt_len <= 0)
		return;
	if (derive_vault_key (password, salt, salt_len, vault_key))
		vault_ok = TRUE;
}

void
blackbug_vault_lock (void)
{
	OPENSSL_cleanse (vault_key, sizeof vault_key);
	vault_ok = FALSE;
}

gboolean
blackbug_vault_ready (void)
{
	return vault_ok;
}

gboolean
blackbug_vault_is_token (const char *s)
{
	return s && strncmp (s, CV_MARKER, CV_MARKER_LEN) == 0;
}

char *
blackbug_vault_encrypt (const char *plain)
{
	char *out;

	if (!plain)
		return NULL;
	if (!vault_ok)
		return g_strdup (plain);	/* no key: keep plaintext, never lose data */

	out = gcm_encrypt (vault_key, CV_MARKER, plain);
	return out ? out : g_strdup (plain);	/* encrypt failed: still don't lose it */
}

char *
blackbug_vault_decrypt (const char *stored)
{
	char *out;

	if (!stored)
		return NULL;

	/* Legacy / unencrypted value: hand it back as-is. */
	if (strncmp (stored, CV_MARKER, CV_MARKER_LEN) != 0)
		return g_strdup (stored);

	if (!vault_ok)
		return g_strdup ("");	/* can't decrypt without the key */

	out = gcm_decrypt (vault_key, CV_MARKER, CV_MARKER_LEN, stored);
	/* Wrong key / tampered: the secret is unrecoverable; return empty rather
	 * than leaking the raw ciphertext token into a password field. */
	return out ? out : g_strdup ("");
}

#endif /* USE_OPENSSL */
