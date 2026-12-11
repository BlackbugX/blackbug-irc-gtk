/* Blackbug.IRC — per-channel catch-up summary ("While you were away").
 *
 * Mirrors the Neo client's catch-up card: while a tab is NOT the one you're
 * looking at, we tally how many messages arrived and who said the most. When
 * you switch back to that tab, we print a one-line recap into the buffer:
 *
 *   🐞 While you were away — 23 new messages · mostly bob (10), alice (7),
 *      carol (3)   4 mentions of you
 *
 * The tally lives only in the GUI layer (a hash keyed by session), so nothing
 * in the protocol core needs to know about it.
 */

#include <string.h>
#include <time.h>

#include <glib.h>

#include "../common/hexchat.h"
#include "../common/text.h"		/* PrintText, text_color_of */
#include "../common/fe.h"

/* Blackbug: only recap when you've genuinely been away from this tab for a
 * long stretch — otherwise, flipping between channels you're actively watching
 * drops a "1 new message" card every time, which reads as spam. We do NOT recap
 * just because you were mentioned: a mention already shows in the 🔔 feed and
 * the tab badge, so surfacing a recap "every now and then" is only noise. */
#define CU_AWAY_SECS   (4 * 3600)	/* must have been away this long (4 hours) */

typedef struct
{
	guint total;			/* messages seen while the tab was in the background */
	guint mentions;			/* how many of those highlighted you */
	time_t since;			/* when the FIRST unread arrived (how long you've been away) */
	GHashTable *talkers;	/* nick (owned) -> count (GUINT in the pointer) */
} CatchUp;

static GHashTable *cu_by_sess = NULL;	/* session* -> CatchUp* */

static CatchUp *
cu_get (session *sess, gboolean create)
{
	CatchUp *cu;

	if (!cu_by_sess)
	{
		if (!create)
			return NULL;
		cu_by_sess = g_hash_table_new (g_direct_hash, g_direct_equal);
	}
	cu = g_hash_table_lookup (cu_by_sess, sess);
	if (!cu && create)
	{
		cu = g_new0 (CatchUp, 1);
		cu->talkers = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
		g_hash_table_insert (cu_by_sess, sess, cu);
	}
	return cu;
}

static void
cu_free (CatchUp *cu)
{
	if (!cu)
		return;
	if (cu->talkers)
		g_hash_table_destroy (cu->talkers);
	g_free (cu);
}

/* a message arrived for a session you weren't looking at */
void
fe_catchup_record (session *sess, const char *nick, int hilight)
{
	CatchUp *cu;
	gpointer v;

	if (!sess || !nick || !nick[0])
		return;

	cu = cu_get (sess, TRUE);
	if (cu->total == 0)
		cu->since = time (NULL);	/* first unread: start the "away" clock */
	cu->total++;
	if (hilight)
		cu->mentions++;

	v = g_hash_table_lookup (cu->talkers, nick);
	g_hash_table_replace (cu->talkers, g_strdup (nick),
								 GUINT_TO_POINTER (GPOINTER_TO_UINT (v) + 1));
}

/* drop any pending tally for a session (close / explicit clear) */
void
fe_catchup_forget (session *sess)
{
	CatchUp *cu;

	if (!cu_by_sess || !sess)
		return;
	cu = g_hash_table_lookup (cu_by_sess, sess);
	if (cu)
	{
		g_hash_table_remove (cu_by_sess, sess);
		cu_free (cu);
	}
}

typedef struct
{
	const char *nick;
	guint n;
} Talker;

static gint
talker_cmp (gconstpointer a, gconstpointer b)
{
	const Talker *ta = a;
	const Talker *tb = b;

	if (tb->n != ta->n)
		return (tb->n > ta->n) ? 1 : -1;	/* busiest first */
	return g_ascii_strcasecmp (ta->nick, tb->nick);
}

/* you switched to this tab — print the recap (if any) and clear the tally */
void
fe_catchup_flush (session *sess)
{
	CatchUp *cu;
	GString *s;
	GList *list = NULL, *l;
	GHashTableIter it;
	gpointer k, v;
	int i;

	if (!cu_by_sess || !sess)
		return;
	cu = g_hash_table_lookup (cu_by_sess, sess);
	if (!cu)
		return;
	if (cu->total == 0)
	{
		fe_catchup_forget (sess);
		return;
	}

	/* Blackbug: suppress recaps unless you've genuinely been away from this tab
	 * for a long stretch (>= 4h). Being pinged is NOT enough on its own — that
	 * already surfaces in the 🔔 feed and the tab badge — so switching tabs no
	 * longer drops a recap card every now and then. */
	{
		long away = (long) (time (NULL) - cu->since);
		gboolean worth = (away >= CU_AWAY_SECS);
		if (!worth)
		{
			fe_catchup_forget (sess);
			return;
		}
	}

	/* rank the talkers */
	g_hash_table_iter_init (&it, cu->talkers);
	while (g_hash_table_iter_next (&it, &k, &v))
	{
		Talker *t = g_new (Talker, 1);
		t->nick = (const char *) k;
		t->n = GPOINTER_TO_UINT (v);
		list = g_list_prepend (list, t);
	}
	list = g_list_sort (list, talker_cmp);

	/* 🐞 = U+1F41E, octal-escaped UTF-8 for -std=gnu89 */
	s = g_string_new ("\002\360\237\220\236 While you were away\002 \342\200\224 ");
	g_string_append_printf (s, "\002%u\002 new message%s",
									cu->total, cu->total == 1 ? "" : "s");

	/* only bother naming talkers when more than one person spoke */
	if (list && list->next)
	{
		g_string_append (s, " \302\267 mostly ");	/* middot */
		i = 0;
		for (l = list; l && i < 3; l = l->next, i++)
		{
			Talker *t = l->data;
			if (i)
				g_string_append (s, ", ");
			/* \003NN colours the nick with its hash colour, \003 resets */
			g_string_append_printf (s, "\003%02d%s\003 (%u)",
											text_color_of ((char *) t->nick), t->nick, t->n);
		}
	}
	else if (list)
	{
		Talker *t = list->data;
		g_string_append_printf (s, " \302\267 all from \003%02d%s\003",
										text_color_of ((char *) t->nick), t->nick);
	}

	if (cu->mentions > 0)
		g_string_append_printf (s, "   \0034%u mention%s of you\003",
										cu->mentions, cu->mentions == 1 ? "" : "s");

	PrintText (sess, s->str);

	g_string_free (s, TRUE);
	g_list_free_full (list, g_free);
	fe_catchup_forget (sess);
}
