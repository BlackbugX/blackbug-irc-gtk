/* Blackbug.IRC — display-side emoticon → emoji.
 *
 * Rewrites classic text emoticons (":)", ";)", "<3") and :shortcode: tokens
 * (":fire:", ":thumbsup:") into real emoji just before a line is drawn in the
 * buffer. This runs in fe_print_text(), AFTER log_write(), so logs and the
 * wire keep the original ASCII — only what you SEE on screen changes.
 *
 * Matching is whitespace-anchored so we never rewrite inside a word or URL:
 * a token must start at the beginning of the line or after a space, and a
 * symbolic emoticon must also end at a space / end / light punctuation.
 */

#include <string.h>
#include <ctype.h>

#include <glib.h>

#include "../common/hexchat.h"
#include "fe-gtk.h"

typedef struct
{
	const char *pat;	/* the ASCII emoticon / :shortcode: */
	const char *emo;	/* UTF-8 replacement (octal-escaped for gnu89) */
	char sym;			/* 1 = symbolic emoticon (needs a trailing boundary) */
} EmojiMap;

/* longest patterns first so ":-)" wins over ":)" */
static const EmojiMap emap[] = {
	{ ":thumbsdown:", "\360\237\221\216", 0 },
	{ ":thumbsup:", "\360\237\221\215", 0 },
	{ ":thinking:", "\360\237\244\224", 0 },
	{ ":rocket:", "\360\237\232\200", 0 },
	{ ":coffee:", "\342\230\225", 0 },
	{ ":shrug:", "\302\257\134\137\050\343\203\204\051\137\057\302\257", 0 },
	{ ":heart:", "\342\235\244\357\270\217", 0 },
	{ ":fire:", "\360\237\224\245", 0 },
	{ ":tada:", "\360\237\216\211", 0 },
	{ ":eyes:", "\360\237\221\200", 0 },
	{ ":wave:", "\360\237\221\213", 0 },
	{ ":poop:", "\360\237\222\251", 0 },
	{ ":clap:", "\360\237\221\217", 0 },
	{ ":pray:", "\360\237\231\217", 0 },
	{ ":cool:", "\360\237\230\216", 0 },
	{ ":wink:", "\360\237\230\211", 0 },
	{ ":100:", "\360\237\222\257", 0 },
	{ ":joy:", "\360\237\230\202", 0 },
	{ ":sob:", "\360\237\230\255", 0 },
	{ ":bug:", "\360\237\220\236", 0 },
	{ ":+1:", "\360\237\221\215", 0 },
	{ ":-1:", "\360\237\221\216", 0 },
	{ ":ok:", "\360\237\221\214", 0 },
	{ ":-)", "\360\237\231\202", 1 },
	{ ":-D", "\360\237\230\204", 1 },
	{ ":-d", "\360\237\230\204", 1 },
	{ ";-)", "\360\237\230\211", 1 },
	{ ":-(", "\360\237\231\201", 1 },
	{ ":-P", "\360\237\230\233", 1 },
	{ ":-p", "\360\237\230\233", 1 },
	{ ":'(", "\360\237\230\242", 1 },
	{ ">:(", "\360\237\230\240", 1 },
	{ "</3", "\360\237\222\224", 1 },
	{ ":)", "\360\237\231\202", 1 },
	{ "=)", "\360\237\231\202", 1 },
	{ ":D", "\360\237\230\204", 1 },
	{ "=D", "\360\237\230\204", 1 },
	{ ":d", "\360\237\230\204", 1 },
	{ "=d", "\360\237\230\204", 1 },
	{ ";)", "\360\237\230\211", 1 },
	{ ":(", "\360\237\231\201", 1 },
	{ "=(", "\360\237\231\201", 1 },
	{ ":P", "\360\237\230\233", 1 },
	{ ":p", "\360\237\230\233", 1 },
	{ "xD", "\360\237\230\206", 1 },
	{ "XD", "\360\237\230\206", 1 },
	{ "xd", "\360\237\230\206", 1 },
	{ ":o", "\360\237\230\256", 1 },
	{ ":O", "\360\237\230\256", 1 },
	{ ":/", "\360\237\230\225", 1 },
	{ ":\\", "\360\237\230\225", 1 },
	{ ":|", "\360\237\230\220", 1 },
	{ "8)", "\360\237\230\216", 1 },
	{ "B)", "\360\237\230\216", 1 },
	{ ":*", "\360\237\230\230", 1 },
	{ ":@", "\360\237\230\240", 1 },
	{ "<3", "\342\235\244\357\270\217", 1 },
	{ ":3", "\360\237\230\272", 1 },
	{ "^^", "\360\237\230\212", 1 },
	{ "o/", "\360\237\221\213", 1 },
	{ "\\o", "\360\237\221\213", 1 },
	{ "D:", "\360\237\230\247", 1 },
};

#define EMAP_N (sizeof emap / sizeof emap[0])

static int
boundary_after (char c)
{
	/* Any control byte (< 0x20) ends a token just like whitespace does: that
	 * covers NUL, tab and newline AND every mIRC formatting code — bold \002,
	 * colour \003, reset \017, reverse \026, italic \035, underline \037, etc.
	 * Without this, "<3\017" at the tail of a coloured run (very common) would
	 * fail the boundary test and never turn into a heart. */
	if ((unsigned char) c < 0x20)
		return 1;
	return c == ' '
		|| c == '.' || c == ',' || c == '!' || c == '?'
		|| c == ')' || c == '(' || c == '"' || c == '\'';
}

/* Returns a newly-allocated emojified copy, or NULL if nothing matched
 * (so the caller can skip the swap entirely in the common case). */
char *
blackbug_emojify (const char *text)
{
	GString *out;
	const char *p;
	int at_start;
	int hit = 0;
	size_t i;

	if (!text || !text[0])
		return NULL;

	/* cheap pre-scan: if there's no ':', ';', '<', '=', 'x', 'X', '8',
	 * 'B', 'o', '^' or '>' there can't be an emoticon — bail fast */
	if (!text[strcspn (text, ":;<=xXB8o^>D\\")])
		return NULL;

	out = g_string_sized_new (strlen (text) + 16);
	p = text;
	at_start = 1;	/* start of line counts as a boundary */

	while (*p)
	{
		int matched = 0;

		if (at_start)
		{
			for (i = 0; i < EMAP_N; i++)
			{
				size_t len = strlen (emap[i].pat);
				if (strncmp (p, emap[i].pat, len) == 0)
				{
					if (emap[i].sym && !boundary_after (p[len]))
						continue;	/* e.g. ":Данило" — not an emoticon */
					g_string_append (out, emap[i].emo);
					p += len;
					matched = 1;
					hit = 1;
					break;
				}
			}
		}

		if (matched)
		{
			/* after an emoji we're no longer at a word start unless a space
			 * follows; let the normal path below decide on the next char */
			at_start = 1;	/* emoji acts like its own token; next can match */
			continue;
		}

		at_start = (*p == ' ' || *p == '\t' || *p == '\n');
		g_string_append_c (out, *p);
		p++;
	}

	if (!hit)
	{
		g_string_free (out, TRUE);
		return NULL;
	}
	return g_string_free (out, FALSE);
}
