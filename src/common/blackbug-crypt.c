/* CloudIRC at-rest encryption for chat history (Blackbug fork of HexChat). */

#include "config.h"

#include <string.h>
#include <glib.h>

#include "blackbug-crypt.h"

#ifndef USE_OPENSSL

/* No TLS/OpenSSL in this build: encryption is simply unavailable. */
gboolean blackbug_crypt_enabled (void) { return FALSE; }
char *blackbug_encrypt (const char *plain) { (void) plain; return NULL; }
char *blackbug_decrypt (const char *token) { (void) token; return NULL; }

#else

#include <openssl/evp.h>
#include <openssl/rand.h>

#define CC_MARKER     "@E@"	/* tags one of our encrypted tokens */
#define CC_MARKER_LEN 3
#define CC_NONCE      12	/* GCM standard nonce */
#define CC_TAG        16	/* GCM auth tag */
#define CC_SALT       "cloudirc.history.v1"	/* fixed app salt for KDF */
#define CC_ITERS      120000

/* -1 = not yet probed, 0 = disabled, 1 = enabled */
static int cc_state = -1;
static unsigned char cc_key[32];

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

char *
blackbug_encrypt (const char *plain)
{
	EVP_CIPHER_CTX *ctx;
	unsigned char nonce[CC_NONCE], tag[CC_TAG];
	unsigned char *blob, *ct;
	int plen, len, ctlen, ok = 0;
	char *b64, *out = NULL;

	cc_init ();
	if (cc_state != 1 || !plain)
		return NULL;

	plen = (int) strlen (plain);
	if (RAND_bytes (nonce, CC_NONCE) != 1)
		return NULL;

	ctx = EVP_CIPHER_CTX_new ();
	if (!ctx)
		return NULL;

	/* blob = nonce || ciphertext || tag */
	blob = g_malloc (CC_NONCE + plen + CC_TAG);
	memcpy (blob, nonce, CC_NONCE);
	ct = blob + CC_NONCE;

	if (EVP_EncryptInit_ex (ctx, EVP_aes_256_gcm (), NULL, NULL, NULL) == 1
		&& EVP_CIPHER_CTX_ctrl (ctx, EVP_CTRL_GCM_SET_IVLEN, CC_NONCE, NULL) == 1
		&& EVP_EncryptInit_ex (ctx, NULL, NULL, cc_key, nonce) == 1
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
		out = g_strconcat (CC_MARKER, b64, NULL);
		g_free (b64);
	}
	g_free (blob);
	return out;
}

char *
blackbug_decrypt (const char *token)
{
	EVP_CIPHER_CTX *ctx;
	guchar *blob;
	gsize blen;
	unsigned char *nonce, *ct, *tag, *pt;
	int ctlen, len, ok = 0;
	char *out = NULL;

	cc_init ();
	if (cc_state != 1 || !token || strncmp (token, CC_MARKER, CC_MARKER_LEN) != 0)
		return NULL;

	blob = g_base64_decode (token + CC_MARKER_LEN, &blen);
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
		&& EVP_DecryptInit_ex (ctx, NULL, NULL, cc_key, nonce) == 1
		&& EVP_DecryptUpdate (ctx, pt, &len, ct, ctlen) == 1)
	{
		int ptlen = len;
		if (EVP_CIPHER_CTX_ctrl (ctx, EVP_CTRL_GCM_SET_TAG, CC_TAG, tag) == 1
			&& EVP_DecryptFinal_ex (ctx, pt + len, &len) == 1)	/* verifies tag */
		{
			ptlen += len;
			pt[ptlen] = 0;
			out = g_strdup ((char *) pt);
			ok = 1;
		}
	}
	EVP_CIPHER_CTX_free (ctx);
	(void) ok;
	g_free (pt);
	g_free (blob);
	return out;
}

#endif /* USE_OPENSSL */
