/* Blackbug.IRC — IRCv3 typing indicators (+typing over TAGMSG).
 *
 * Receiving: proto-irc calls fe_typing_set() when a TAGMSG carries +typing.
 * We keep a per-session set of who's typing, show "nick is typing…" in the
 * topic bar for the active tab, and auto-expire each typer after a few seconds
 * (the spec says clients refresh every ~3s while still typing).
 *
 * Sending: blackbug_typing_local() is called as you type in the input box; it
 * throttles an "+typing=active" TAGMSG to the current channel (once per 3s),
 * and fires one "+typing=done" when you stop.
 */

#include <string.h>
#include <time.h>

#include <gtk/gtk.h>

#include "../common/hexchat.h"
#include "../common/hexchatc.h"		/* current_tab, prefs */
#include "../common/server.h"		/* tcp_sendf */
#include "../common/fe.h"
#include "fe-gtk.h"
#include "maingui.h"
#include "blackbug-typing.h"

#define TYPING_EXPIRE  6		/* seconds before a stale typer is dropped */
#define LOCAL_RESEND   3		/* seconds between our active TAGMSGs */
#define LOCAL_STOP     5		/* idle seconds before we send done */

typedef struct { char *nick; time_t when; } Typer;

typedef struct
{
	GSList *typers;		/* Typer* (remote people typing to us) */
	guint   tick;		/* GSource that expires them + repaints */
	/* local send state */
	time_t  last_sent;	/* when we last sent +typing=active */
	guint   stop_tag;	/* GSource that will send +typing=done */
} Typing;

static GHashTable *ty_by_sess;		/* session* -> Typing* */

static Typing *
ty_get (session *sess, gboolean create)
{
	Typing *t;
	if (!ty_by_sess)
	{
		if (!create)
			return NULL;
		ty_by_sess = g_hash_table_new (g_direct_hash, g_direct_equal);
	}
	t = g_hash_table_lookup (ty_by_sess, sess);
	if (!t && create)
	{
		t = g_new0 (Typing, 1);
		g_hash_table_insert (ty_by_sess, sess, t);
	}
	return t;
}

/* compose the label text for a session's current typers */
static void
ty_paint (session *sess, Typing *t)
{
	GtkWidget *lbl;
	int n;

	if (!sess->gui || !sess->gui->bb_typing_label)
		return;
	if (sess != current_tab)	/* badge is shared across tabs: only the active one */
		return;

	lbl = sess->gui->bb_typing_label;
	n = t ? g_slist_length (t->typers) : 0;

	if (n == 0)
	{
		gtk_label_set_text (GTK_LABEL (lbl), "");
		gtk_widget_hide (lbl);
		return;
	}

	{
		Typer *first = t->typers->data;
		char *esc = g_markup_escape_text (first->nick, -1);
		char *mk;
		if (n == 1)
			mk = g_strdup_printf ("<span size='small' style='italic' foreground='#7dd3fc'>\342\234\215 %s is typing\342\200\246</span>", esc);
		else if (n == 2)
		{
			Typer *second = t->typers->next->data;
			char *e2 = g_markup_escape_text (second->nick, -1);
			mk = g_strdup_printf ("<span size='small' style='italic' foreground='#7dd3fc'>\342\234\215 %s and %s are typing\342\200\246</span>", esc, e2);
			g_free (e2);
		}
		else
			mk = g_strdup_printf ("<span size='small' style='italic' foreground='#7dd3fc'>\342\234\215 %s and %d others are typing\342\200\246</span>", esc, n - 1);
		gtk_label_set_markup (GTK_LABEL (lbl), mk);
		gtk_widget_show (lbl);
		g_free (mk);
		g_free (esc);
	}
}

static void
ty_drop (Typing *t, const char *nick)
{
	GSList *l;
	for (l = t->typers; l; l = l->next)
	{
		Typer *tp = l->data;
		if (!g_ascii_strcasecmp (tp->nick, nick))
		{
			g_free (tp->nick);
			g_free (tp);
			t->typers = g_slist_delete_link (t->typers, l);
			return;
		}
	}
}

/* expire stale typers once a second; stop the timer when nobody's left */
static gboolean
ty_tick (gpointer data)
{
	session *sess = data;
	Typing *t = ty_get (sess, FALSE);
	time_t now = time (NULL);
	GSList *l, *next;

	if (!t)
		return FALSE;

	for (l = t->typers; l; l = next)
	{
		Typer *tp = l->data;
		next = l->next;
		if (now - tp->when >= TYPING_EXPIRE)
		{
			g_free (tp->nick);
			g_free (tp);
			t->typers = g_slist_delete_link (t->typers, l);
		}
	}

	ty_paint (sess, t);

	if (!t->typers)
	{
		t->tick = 0;
		return FALSE;	/* remove source */
	}
	return TRUE;
}

/* --- receiving: called from proto-irc on an inbound +typing TAGMSG --- */
void
fe_typing_set (session *sess, const char *nick, int state)
{
	Typing *t;

	if (!sess || !nick || !nick[0])
		return;

	t = ty_get (sess, TRUE);

	if (state == 1)	/* active */
	{
		GSList *l;
		Typer *tp = NULL;
		for (l = t->typers; l; l = l->next)
		{
			Typer *x = l->data;
			if (!g_ascii_strcasecmp (x->nick, nick))
			{
				tp = x;
				break;
			}
		}
		if (!tp)
		{
			tp = g_new0 (Typer, 1);
			tp->nick = g_strdup (nick);
			t->typers = g_slist_append (t->typers, tp);
		}
		tp->when = time (NULL);
		if (!t->tick)
			t->tick = g_timeout_add (1000, ty_tick, sess);
	}
	else		/* paused / done */
	{
		ty_drop (t, nick);
	}

	ty_paint (sess, t);
}

/* repaint the active tab's badge (called on tab switch via fe_set_title) */
void
blackbug_typing_refresh (session *sess)
{
	ty_paint (sess, ty_get (sess, FALSE));
}

void
blackbug_typing_forget (session *sess)
{
	Typing *t = ty_get (sess, FALSE);
	GSList *l;
	if (!t)
		return;
	for (l = t->typers; l; l = l->next)
	{
		Typer *tp = l->data;
		g_free (tp->nick);
		g_free (tp);
	}
	g_slist_free (t->typers);
	if (t->tick)
		g_source_remove (t->tick);
	if (t->stop_tag)
		g_source_remove (t->stop_tag);
	g_hash_table_remove (ty_by_sess, sess);
	g_free (t);
}

/* --- sending --- */

static char *
ty_target (session *sess)
{
	if ((sess->type == SESS_CHANNEL || sess->type == SESS_DIALOG) && sess->channel[0])
		return sess->channel;
	return NULL;
}

/* fires LOCAL_STOP seconds after the last keystroke: tell peers we stopped */
static gboolean
ty_send_done (gpointer data)
{
	session *sess = data;
	Typing *t = ty_get (sess, FALSE);
	char *target = ty_target (sess);

	if (t)
		t->stop_tag = 0;
	if (target && sess->server && sess->server->connected
		 && sess->server->have_message_tags)
		tcp_sendf (sess->server, "@+typing=done TAGMSG %s\r\n", target);
	if (t)
		t->last_sent = 0;
	return FALSE;
}

/* called as the user types in the input box */
void
blackbug_typing_local (session *sess)
{
	Typing *t;
	char *target;
	time_t now;

	if (!sess || !sess->server || !sess->server->connected)
		return;
	if (!sess->server->have_message_tags)
		return;
	target = ty_target (sess);
	if (!target)
		return;

	t = ty_get (sess, TRUE);
	now = time (NULL);

	if (now - t->last_sent >= LOCAL_RESEND)
	{
		tcp_sendf (sess->server, "@+typing=active TAGMSG %s\r\n", target);
		t->last_sent = now;
	}

	/* (re)arm the "stopped typing" timer */
	if (t->stop_tag)
		g_source_remove (t->stop_tag);
	t->stop_tag = g_timeout_add (LOCAL_STOP * 1000, ty_send_done, sess);
}
