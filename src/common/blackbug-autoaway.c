/* Blackbug.IRC — auto-away with personality.
 *
 * When you've been idle for a while we mark you away on every connected
 * server with a playful 🐞 message that carries the time, e.g.
 *
 *   🐞 away since 14:32 - The channel is quiet... suspiciously quiet.
 *
 * There is NO auto-back: once you're away you stay away until you come back
 * yourself with /back (or /away). Touching the keyboard only resets the idle
 * clock, so after a manual /back you get a fresh idle window before the next
 * auto-away. A short, colourful note is printed locally when you drift away.
 */

#include <string.h>
#include <time.h>

#include <glib.h>

#include "hexchat.h"
#include "server.h"		/* serv_list, server */
#include "hexchatc.h"	/* prefs */
#include "text.h"		/* PrintTextf */
#include "blackbug-autoaway.h"

static time_t aa_last_active;	/* last time the user did something */

/* Blackbug personality — kept ASCII so the away reason travels cleanly */
static const char *const aa_quotes[] = {
	"The channel is quiet... suspiciously quiet.",
	"Your bouncer kept the seat warm.",
	"Stepped away - the bug stands guard.",
	"Gone to touch grass. Back soon.",
	"AFK: feeding the ladybug.",
	"Idle hands, busy bouncer.",
	"Away, but the logs remember everything.",
	"Catching some Zzz... ping me if it's urgent.",
	"Off conquering the real world, brb.",
	"Lurking from the shadows.",
	"Reticulating splines...",
	"Be right back - the kettle's on.",
};
#define AA_NQUOTES (sizeof aa_quotes / sizeof aa_quotes[0])

static const char *
aa_pick_quote (void)
{
	return aa_quotes[g_random_int_range (0, AA_NQUOTES)];
}

/* vivid rainbow palette (mIRC colour indices) — "flying colours" */
static const char *const aa_palette[] = {
	"04", "07", "08", "09", "11", "12", "13"	/* red orange yellow green cyan blue pink */
};
#define AA_NCOLORS (sizeof aa_palette / sizeof aa_palette[0])

/* the away reason sent to the server: 🐞 + friendly date & 12h time + a random
 * quote, then splashed word-by-word in randomised rainbow colours (a fresh
 * colour run every time it fires). 2-digit colour codes so they never merge
 * with a following digit; colours are applied per word so multi-byte UTF-8
 * (the 🐞) is never split mid-sequence. */
static char *
aa_build_reason (const char *quote, struct tm *lt)
{
	char plain[320];
	char date[64];
	int h24 = lt ? lt->tm_hour : 0;
	int h12 = h24 % 12;
	const char *ampm = h24 < 12 ? "AM" : "PM";
	GString *out;
	gchar **words;
	guint i, start;

	if (h12 == 0)
		h12 = 12;

	if (lt)
		strftime (date, sizeof date, "%a %b %-d", lt);	/* e.g. "Fri Dec 12" */
	else
		g_strlcpy (date, "today", sizeof date);

	g_snprintf (plain, sizeof plain,
				"\360\237\220\236 away since %s, %d:%02d %s - %s",
				date, h12, lt ? lt->tm_min : 0, ampm, quote);

	out = g_string_new (NULL);
	words = g_strsplit (plain, " ", -1);
	start = g_random_int_range (0, AA_NCOLORS);
	for (i = 0; words[i]; i++)
	{
		if (i)
			g_string_append_c (out, ' ');
		g_string_append_printf (out, "\003%s%s",
								aa_palette[(start + i) % AA_NCOLORS], words[i]);
	}
	g_string_append_c (out, '\017');	/* reset so later text isn't tinted */
	g_strfreev (words);
	return g_string_free (out, FALSE);
}

/* called ~every 30s from hexchat_reinit_timers' timer */
int
blackbug_autoaway_check (void *unused)
{
	GSList *l;
	time_t now;
	struct tm *lt;
	long idle;
	char *reason = NULL;
	int h12;
	const char *ampm;

	if (!prefs.hex_blackbug_autoaway)
		return 1;

	now = time (NULL);
	if (aa_last_active == 0)
		aa_last_active = now;		/* first tick: start the clock now */

	idle = (long) (now - aa_last_active);
	if (idle < (long) prefs.hex_blackbug_autoaway_mins * 60)
		return 1;

	lt = localtime (&now);
	h12 = (lt ? lt->tm_hour : 0) % 12;
	if (h12 == 0)
		h12 = 12;
	ampm = (lt ? lt->tm_hour : 0) < 12 ? "AM" : "PM";

	for (l = serv_list; l; l = l->next)
	{
		server *serv = l->data;
		const char *quote;

		if (!serv->connected || serv->is_away)
			continue;

		quote = aa_pick_quote ();		/* a fresh quote per server */
		reason = aa_build_reason (quote, lt);

		serv->p_set_away (serv, reason);
		g_free (serv->last_away_reason);
		serv->last_away_reason = g_strdup (reason);
		serv->blackbug_auto_away = 1;

		if (serv->front_session)
			PrintTextf (serv->front_session,
				"\0038\002\360\237\220\236\002\017 auto-away \0032(since %d:%02d %s)\017  \0039\"%s\"\017",
				h12, lt ? lt->tm_min : 0, ampm, quote);

		g_free (reason);
		reason = NULL;
	}

	return 1;
}

/* Called on any user activity (keypress in the input box).
 *
 * This only resets the idle clock — it does NOT bring you back. Auto-away is a
 * one-way trip: you return on your own with /back. Resetting the clock here
 * means that after a manual /back you get a full idle window again before the
 * next auto-away, instead of being re-awayed immediately. */
void
blackbug_autoaway_activity (void)
{
	aa_last_active = time (NULL);
}
