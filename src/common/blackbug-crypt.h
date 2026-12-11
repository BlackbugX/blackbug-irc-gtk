/* CloudIRC at-rest encryption for chat history (Blackbug fork of HexChat).
 *
 * Transparent AES-256-GCM for scrollback text. The key is derived from the
 * BLACKBUG_LOG_KEY environment variable (set it in the bot/user environment,
 * never stored on disk by us). With no key set, encryption is OFF and history
 * is written/read as plaintext exactly like upstream — fully backward
 * compatible, and old plaintext lines still load after a key is added. */

#ifndef BLACKBUG_CRYPT_H
#define BLACKBUG_CRYPT_H

#include <glib.h>

/* TRUE once BLACKBUG_LOG_KEY is set and a key could be derived. */
gboolean blackbug_crypt_enabled (void);

/* Encrypt `plain` -> newly-allocated "@E@<base64>" token (free with g_free).
 * Returns NULL when encryption is disabled or on error (caller writes plain). */
char *blackbug_encrypt (const char *plain);

/* If `token` is one of our "@E@..." tokens, decrypt to a newly-allocated
 * string (free with g_free). Returns NULL for a non-token or on failure, so
 * the caller can fall back to treating the input as plaintext. */
char *blackbug_decrypt (const char *token);

/* ---- credential vault (Neo approach: Argon2id key from the app-lock
 * password, AES-256-GCM, held in memory only) --------------------------------
 *
 * Used to encrypt saved server/ZNC passwords in servlist.conf at rest. Call
 * blackbug_vault_unlock() once, right after a successful app-lock unlock, with
 * the password and a persisted random salt. Thereafter encrypt/decrypt wrap
 * individual secrets. With no key set (no lock / wrong build) encrypt and
 * decrypt pass the value through unchanged, so secrets stay plaintext exactly
 * like upstream and nothing is lost. */

/* Derive and hold the vault key (Argon2id, PBKDF2 fallback). Safe to call with
 * a wrong/empty password — it simply leaves the vault not-ready. */
void blackbug_vault_unlock (const char *password, const unsigned char *salt, int salt_len);

/* Wipe the in-memory vault key. */
void blackbug_vault_lock (void);

/* TRUE once a vault key is held (unlock happened and OpenSSL is present). */
gboolean blackbug_vault_ready (void);

/* TRUE if `s` is already one of our encrypted vault tokens ("@V@…"). Lets a
 * caller spot legacy plaintext that should be re-saved encrypted. */
gboolean blackbug_vault_is_token (const char *s);

/* Wrap a secret for on-disk storage: "@V@<base64>" when the vault is ready,
 * otherwise a plain copy of the input. Never returns NULL for non-NULL input.
 * Free with g_free. */
char *blackbug_vault_encrypt (const char *plain);

/* Reverse: decrypt a "@V@..." token, pass a non-token value through unchanged,
 * or return "" if a token can't be decrypted under the current key. Never
 * returns NULL for non-NULL input. Free with g_free. */
char *blackbug_vault_decrypt (const char *stored);

#endif
