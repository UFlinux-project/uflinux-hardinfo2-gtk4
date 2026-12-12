/*
 *    HardInfo - Displays System Information
 *    Copyright (C) 2003-2008 L. A. F. Pereira <l@tia.mat.br>
 *
 *    This program is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation, version 2 or later.
 *
 *    This program is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301 USA
 */

#include <report.h>
#include <stdio.h>
#include <ctype.h>
#include <string.h>
#include <shell.h>
#include <iconcache.h>
#include <shellapp.h>
#include <hardinfo.h>
#include <config.h>
#include "uri_handler.h"
#include "menu.h"

gint columns=0;//set by subtitle and propagates down
gint cols=0;//set by details and propagates down

static const struct {
    const char *extension;
    ReportContext *(*create)(void);
} file_types[N_REPORT_FORMAT] = {
    [REPORT_FORMAT_HTML]  = {".html", report_context_html_new},
    [REPORT_FORMAT_TEXT]  = {".txt", report_context_text_new},
    [REPORT_FORMAT_SHELL] = {".txt", report_context_shell_new},
};

/* virtual functions */
void report_header(ReportContext * ctx)
{ ctx->header(ctx); }

void report_footer(ReportContext * ctx)
{ ctx->footer(ctx); }

void report_title(ReportContext * ctx, gchar * text)
{ ctx->title(ctx, text); }

void report_subtitle(ReportContext * ctx, gchar * text)
{ ctx->subtitle(ctx, text); }

void report_subsubtitle(ReportContext * ctx, gchar * text)
{ ctx->subsubtitle(ctx, text); }

void report_key_value(ReportContext * ctx, gchar *key, gchar *value, gsize longest_key)
{ ctx->keyvalue(ctx, key, value, longest_key); }

void report_details_start(ReportContext *ctx, gchar *key, gchar *value, gsize longest_key)
{ ctx->details_start(ctx, key, value, longest_key); }

void report_details_section(ReportContext *ctx, gchar *label)
{ ctx->details_section(ctx, label); }

void report_details_keyvalue(ReportContext *ctx, gchar *key, gchar *value, gsize longest_key)
{ ctx->details_keyvalue(ctx, key, value, longest_key); }

void report_details_end(ReportContext *ctx)
{ ctx->details_end(ctx); }
/* end virtual functions */

gint report_get_visible_columns(ReportContext *ctx)
{
    gint columns;

    /* Column count starts at two, since we always have at least
       two columns visible. */
    columns = 2;

    /* Either the Progress column or the Value column is available at
       the same time. So we don't count them. */

    if (ctx->columns & REPORT_COL_EXTRA1)
      columns++;

    if (ctx->columns & REPORT_COL_EXTRA2)
      columns++;

    return columns;
}

gchar *icon_name_css_id(const gchar *file) {
    gchar *safe = g_strdup_printf("icon-%s", file);
    gchar *p = safe;
    while(*p) {
        if (!isalnum(*p))
            *p = '-';
        p++;
    }
    return safe;
}

gchar *make_icon_css(const gchar *file) {
    if (!file || *file == 0)
        return g_strdup("");
    gchar *ret = NULL;
    gchar *path = g_build_filename(params.path_data, "pixmaps", file, NULL);
    char *contents = NULL;
    gsize length = 0;
    if ( g_file_get_contents(path, &contents, &length, NULL) ) {
        gchar *css_class = icon_name_css_id(file);
        const char *ctype = "image/png";
        if (g_str_has_suffix(file, ".svg") )
            ctype = "image/svg+xml";
        gchar *b64data = g_base64_encode((unsigned char*)contents, length);
        ret = g_strdup_printf(
            ".%s\n"
            "{ content: url(data:%s;base64,%s); }\n",
            css_class ? css_class : "",
            ctype, b64data );
        g_free(b64data);
        g_free(css_class);
    }
    g_free(contents);
    g_free(path);
    return ret ? ret : g_strdup("");
}

void cache_icon(ReportContext *ctx, const gchar *file) {
    if (!ctx->icon_data) return;
    if (!g_hash_table_lookup(ctx->icon_data, file) )
        g_hash_table_insert(ctx->icon_data, g_strdup(file), make_icon_css(file));
}

void report_context_configure(ReportContext * ctx, GKeyFile * keyfile)
{
    gchar **keys;
    const gchar *group = "$ShellParam$";

    g_clear_pointer(&ctx->icon_refs, g_hash_table_unref);
    ctx->icon_refs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);

    keys = g_key_file_get_keys(keyfile, group, NULL, NULL);
    if (keys) {
      gint i = 0;

      for (; keys[i]; i++) {
        gchar *key = keys[i];

        if (g_str_equal(key, "ShowColumnHeaders")) {
          ctx->show_column_headers = g_key_file_get_boolean(keyfile, group, key, NULL);
        } else if (g_str_has_prefix(key, "ColumnTitle")) {
          gchar *value, *title = strchr(key, '$');

          if (!title) {
                  DEBUG("couldn't find column title");
                  break;
          }
          title++;
          if (!*title) {
                  DEBUG("title is empty");
                  break;
          }

          value = g_key_file_get_value(keyfile, group, key, NULL);
          if (g_str_equal(title, "Extra1")) {
                  ctx->columns |= REPORT_COL_EXTRA1;
          } else if (g_str_equal(title, "Extra2")) {
                  ctx->columns |= REPORT_COL_EXTRA2;
          } else if (g_str_equal(title, "Value")) {
                  ctx->columns |= REPORT_COL_VALUE;
          } else if (g_str_equal(title, "TextValue")) {
                  ctx->columns |= REPORT_COL_TEXTVALUE;
          } else if (g_str_equal(title, "Progress")) {
                  ctx->columns |= REPORT_COL_PROGRESS;
          }

          g_hash_table_replace(ctx->column_titles,
                               g_strdup(title), value);
        } else if (g_str_equal(key, "ViewType")) {
          if (g_key_file_get_integer(keyfile, group, "ViewType", NULL) == SHELL_VIEW_PROGRESS) {
            ctx->columns &= ~REPORT_COL_VALUE;
            ctx->columns |= REPORT_COL_PROGRESS;
          }
        } else if (g_str_has_prefix(key, "Icon$")) {
            gchar *ikey = g_utf8_strchr(key, -1, '$');
            gchar *tag = key_mi_tag(ikey);
            gchar *icon = g_key_file_get_value(keyfile, group, key, NULL);
            cache_icon(ctx, icon);
            g_hash_table_insert(ctx->icon_refs, tag, icon);
        }
      }

      g_strfreev(keys);
    }

}

static void report_html_details_start(ReportContext *ctx, gchar *key, gchar *value, gsize longest_key) {
    cols = 2;//always 2 cols in details
    report_key_value(ctx, key, value, longest_key);
    ctx->parent_columns = ctx->columns;
    ctx->columns = REPORT_COL_VALUE;
    g_string_append_printf(ctx->output, "<tr><td colspan=\"%d\"><table class=\"details\">\n", columns+1);//above
}

static void report_html_details_end(ReportContext *ctx) {
    g_string_append_printf(ctx->output, "</table></td></tr>\n");
    ctx->columns = ctx->parent_columns;
    ctx->parent_columns = 0;
}

void report_details(ReportContext *ctx, gchar *key, gchar *value, gchar *details, gsize longest_key)
{
    GKeyFile *key_file = g_key_file_new();
    gchar **groups;
    gint i;

    report_details_start(ctx, key, value, longest_key);
    ctx->in_details = TRUE;

    g_key_file_load_from_data(key_file, details, strlen(details), 0, NULL);
    groups = g_key_file_get_groups(key_file, NULL);

    for (i = 0; groups[i]; i++) {
        gchar *group, *tmpgroup;
        gchar **keys;
        gint j;

        if (groups[i][0] == '$') {
            continue;
        }

        group = groups[i];

        tmpgroup = g_strdup(group);
        strend(group, '#');

        report_details_section(ctx, group);

        keys = g_key_file_get_keys(key_file, tmpgroup, NULL, NULL);

        gsize longest_key = 0;
        for (j = 0; keys[j]; j++) {
            gchar *lbl=NULL;
            key_get_components(keys[j], NULL, NULL, NULL, &lbl, NULL);
            longest_key = MAX(longest_key, strlen(lbl));
            g_free(lbl);
        }

        for (j = 0; keys[j]; j++) {
            gchar *key = keys[j];
            gchar *raw_value, *value;

            raw_value = g_key_file_get_value(key_file, tmpgroup, key, NULL);
            value = g_strcompress(raw_value); /* un-escape \n, \t, etc */

            if (g_utf8_validate(key, -1, NULL) && g_utf8_validate(value, -1, NULL)) {
                strend(key, '#');

                if (g_str_equal(value, "...")) {
                    g_free(value);
                    if (!(value = ctx->entry->fieldfunc(key))) {
                        value = g_strdup("...");
                    }
                }

                report_details_keyvalue(ctx, key, value, longest_key);

            }

            g_free(value);
            g_free(raw_value);
        }

        g_strfreev(keys);
        g_free(tmpgroup);
    }

    g_strfreev(groups);
    g_key_file_free(key_file);
    g_free(details);

    ctx->in_details = FALSE;
    report_details_end(ctx);
}

static void report_table_shell_dump(ReportContext *ctx, gchar *key_file_str, int level)
{
    gchar *text=NULL, *p, *next_nl, *eq, *indent;
    gchar *key, *value;

    indent = g_strnfill(level * 4, ' ');

    if (key_file_str) {
        p = text = g_strdup(key_file_str);
        while( (next_nl = strchr(p, '\n')) ) {
            *next_nl = 0;
            eq = strchr(p, '=');
            if (*p != '[' && eq) {
                *eq = 0;
                key = p; value = eq + 1;

                g_string_append_printf(ctx->output, "%s%s=%s\n", indent, key, value);
                if (ctx->entry->morefunc && key_is_flagged(key) && (key_wants_details(key) || params.force_all_details)) {
                    gchar *mi_tag = key_mi_tag(key);
                    gchar *mi_data = ctx->entry->morefunc(mi_tag); /*const*/

                    if (mi_data && level < 8)
                        report_table_shell_dump(ctx, mi_data, level + 1);
                    g_free(mi_data);

                    g_free(mi_tag);
                }

            } else
                g_string_append_printf(ctx->output, "%s%s\n", indent, p);
            p = next_nl + 1;
        }
    }
    g_free(text);
    g_free(indent);
    return;
}

void report_table(ReportContext * ctx, gchar * text)
{
    GKeyFile *key_file = NULL;
    gchar **groups;
    gint i;

    if (ctx->format == REPORT_FORMAT_SHELL) {
        report_table_shell_dump(ctx, text, 0);
        g_free(text);
        return;
    }

    key_file = g_key_file_new();

    /* make only "Value" column visible ("Key" column is always visible) */
    ctx->columns = REPORT_COL_VALUE;
    ctx->show_column_headers = FALSE;

    /**/
    g_key_file_load_from_data(key_file, text, strlen(text), 0, NULL);
    groups = g_key_file_get_groups(key_file, NULL);

    for (i = 0; groups[i]; i++) {
        if (groups[i][0] == '$') {
            report_context_configure(ctx, key_file);
            break;
        }
    }

    for (i = 0; groups[i]; i++) {
        gchar *group, *tmpgroup;
        gchar **keys;
        gint j;

        if (groups[i][0] == '$') {
            continue;
        }

        group = groups[i];

        tmpgroup = g_strdup(group);
        strend(group, '#');

        report_subsubtitle(ctx, group);

        keys = g_key_file_get_keys(key_file, tmpgroup, NULL, NULL);

        gsize longest_key = 0;
        for (j = 0; keys[j]; j++) {
            gchar *lbl=NULL;
            key_get_components(keys[j], NULL, NULL, NULL, &lbl, NULL);
            longest_key = MAX(longest_key, strlen(lbl));
            g_free(lbl);
        }

        for (j = 0; keys[j]; j++) {
            gchar *key = keys[j];
            gchar *raw_value, *value;

            raw_value = g_key_file_get_value(key_file, tmpgroup, key, NULL);
            value = g_strcompress(raw_value); /* un-escape \n, \t, etc */

            if (g_utf8_validate(key, -1, NULL) && g_utf8_validate(value, -1, NULL)) {
                strend(key, '#');

                if (g_str_equal(value, "...")) {
                    g_free(value);
                    if (!(value = ctx->entry->fieldfunc(key))) {
                        value = g_strdup("...");
                    }
                }

                if ( key_is_flagged(key) ) {
                    gchar *mi_tag = key_mi_tag(key);
                    gchar *mi_data = NULL; /*const*/

                    if (ctx->entry->morefunc && (key_wants_details(key) || params.force_all_details))
                        mi_data = ctx->entry->morefunc(mi_tag);

                    if (mi_data)
                        report_details(ctx, key, value, mi_data, longest_key);
                    else
                        report_key_value(ctx, key, value, longest_key);

                    g_free(mi_tag);
                } else {
                    report_key_value(ctx, key, value, longest_key);
                }

            }

            g_free(value);
            g_free(raw_value);
        }

        g_strfreev(keys);

        g_free(tmpgroup);
    }

    g_strfreev(groups);
    g_key_file_free(key_file);
    g_free(text);
}

static void report_html_header(ReportContext * ctx)
{
    g_string_printf(ctx->output, "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Final//EN\">\n"
	 "<html><head>\n" "<title>UFlinux System Information (%s)</title>\n"
	 "<meta http-equiv=\"Content-Type\" content=\"text/html; charset=utf-8\">\n"
	 "<style>\n"
	 "    body { background: #003B46 }\n"
	 "    table { width: 90vw; border-collapse: collapse; margin: 25px 0 2rem 20px; font-size: 0.9em; "
	 "            font-family: sans-serif; box-shadow: 0 0 20px rgba(0, 0, 0, 0.15); background: #07575B; }\n"
	 "    table tr:hover td:not(.stitle, .sstitle, .icon_subtitle)  { background-color: #C4DFE6 !important; color: #07575B; }\n"
	 "    .title  { font: bold 3em serif; color: #07575B; margin: 0 20px 0 20px; padding: 0 0 10px 0; "
	 "              font-family: Arial, sans-serif; -webkit-text-stroke: 1px #C4DFE6; text-shadow: 2px 2px 2px #C4DFE6; }\n"
	 "    .stitle { font: bold 2em sans-serif; padding: 10px 0 10px 10px; color: #07575B; font-family: Arial, sans-serif; }\n"
	 "    .sstitle{ font: bold 1.25em serif; padding: 10px 0 10px 10px; color: #C4DFE6; font-family: Arial, sans-serif; "
	 "              background: #07575B; border-bottom: 2px solid #009879; border-top: 2px solid #009879;}\n"
	 "    .hilight  { font: bold 1em sans-serif; color: orange; padding: 2px; font-family: Arial, sans-serif; min-width: auto; width: 300px !important; }\n"
	 "    .field  { font: 1em sans-serif; color: #C4DFE6; padding: 2px; font-family: Arial, sans-serif; min-width: auto; width: 300px !important; }\n"
	 "    .value  { font: 1em sans-serif; color: #C4DFE6; font-family: Arial, sans-serif; }\n"
	 "    table.details { margin-left: 0px;min-width:auto;width:100%%; }\n"
	 "    tr:nth-of-type(1) { background-color: #009879; color: #ffffff; text-align: left; }\n"
	 "    tr:last-of-type { border-bottom: 2px solid #009879; }\n"
	 "    td.icon_subtitle { width: 30px; }\n"
	 "    td.icon_subtitle img { width: 4.0em; padding: 0.28em 0 0 0.28em; }\n"
	 "    td:not(.stitle, .sstitle, .icon_subtitle) { padding: 12px 15px; border-bottom: 1px solid #dddddd; }\n"
	 "    td.icon { min-width: 27px; }\n"
	 "    td.icon img  { width: 2.2em; }\n"
	 "    td.icon div { display: block; box-sizing: border-box; -moz-box-sizing: border-box; width: 1.2em; "
	 "                  height: 1.2em; background-position: right; }\n"
	 "    td.icon_subtitle div { display: block; box-sizing: border-box; -moz-box-sizing: border-box; margin-left: 15px; "
	 "                           width: 1.8em; height: 1.8em; background-position: right; }\n"
	 "    @media print { table { width: 90%% ; border-collapse: collapse; margin: 25px 0 2rem 20px; font-size: 0.9em; "
	 "                           font-family: sans-serif; box-shadow: 0 0 20px rgba(0, 0, 0, 0.15); background: #07575B; } "
	 "                 }\n"
	 "</style>\n" "</head><body>\n",
	 VERSION);
}

static void report_html_footer(ReportContext * ctx)
{
    g_string_append(ctx->output, "</table>");
    g_string_append(ctx->output, "<style>\n");
    GList *l = NULL, *keys = g_hash_table_get_keys(ctx->icon_data);
    for(l = keys; l; l = l->next) {
        gchar *data = g_hash_table_lookup(ctx->icon_data, (gchar*)l->data);
        if (data)
            g_string_append(ctx->output, data);
    }
    g_list_free(keys);
    g_string_append(ctx->output, "</style>\n");
    g_string_append(ctx->output, "</html>");
}

static void report_html_title(ReportContext * ctx, gchar * text)
{
    if (!ctx->first_table) {
        g_string_append_printf(ctx->output, "</table>");
    } else {
        ctx->first_table = FALSE;
    }

    g_string_append_printf(ctx->output, "<h1 class=\"title\">%s</h1>", text);
}

static void report_html_subtitle(ReportContext * ctx, gchar * text)
{
    columns = strstr(text,"GPUs")?2:strstr(text,"Memory Device List")?4:(strstr(text,"Processor")?4:report_get_visible_columns(ctx));

    if (!ctx->first_sub_table) {
      g_string_append_printf(ctx->output, "</table>");
    } else {
      ctx->first_sub_table = FALSE;
    }

    gchar *icon = NULL;
    if (ctx->entry->icon_file) {
        gchar *icon_class = icon_name_css_id(ctx->entry->icon_file);
        icon = g_strdup_printf("<img class=\"%s\"/>", icon_class);
        g_free(icon_class);
    } else {
        icon = g_strdup("");
    }

    g_string_append_printf(ctx->output, "<table><tr><td class=\"icon_subtitle\">%s</td><td colspan=\"%d\" class=\"stitle\">%s</td></tr>\n",
				   icon,
				   columns,
				   text);
    g_free(icon);
}

static void report_html_subsubtitle(ReportContext * ctx, gchar * text)
{
    g_string_append_printf(ctx->output, "<tr><td colspan=\"%d\" class=\"sstitle\">%s</td></tr>\n",
				  columns+1,
				  text);
}

static void report_html_details_subsubtitle(ReportContext * ctx, gchar * text)
{
    g_string_append_printf(ctx->output, "<tr><td colspan=\"%d\" class=\"sstitle\">%s</td></tr>\n",
				  cols+1,
				  text);
}

static void report_html_key_value(ReportContext * ctx, gchar *key, gchar *value, gsize longest_key)
{
    gchar **values;
    gint i, mc;

    gboolean highlight = key_is_highlighted(key);
    gchar *tag = key_mi_tag(key);
    gchar *icon = tag ? (gchar*)g_hash_table_lookup(ctx->icon_refs, tag) : NULL;
    g_free(tag);
    /* icon from the table is const, so can be re-used without free */
    if (icon) {
        gchar *icon_class = icon_name_css_id(icon);
        icon = g_strdup_printf("<img class=\"%s\"/>", icon_class);
        g_free(icon_class);
    } else
        icon = g_strdup("");

    gchar *name = (gchar*)key_get_name(key);

    if (columns == 2) {
      g_string_append_printf(ctx->output, "<tr><td class=\"icon\">%s</td><td class=\"%s\">%s</td>"
				     "<td class=\"%s\">%s</td></tr>\n",
				     icon,
				     highlight ? "hilight" : "field",
				     name,
				     highlight ? "hilight" : "value",
				     value);
    } else {
      values = g_strsplit(value, "|", columns);
      mc = g_strv_length(values) - 1;

      g_string_append_printf(ctx->output, "\n<tr>\n<td class=\"icon\">%s</td><td class=\"%s\">%s</td>", icon, highlight ? "hilight" : "field", name);

      for (i = columns-2; i >= 0; i--) {
        g_string_append_printf(ctx->output, "<td class=\"value\">%s</td>",
                                       (i<=mc)?values[i]:"");
      }

      g_string_append_printf(ctx->output, "</tr>\n");

      g_strfreev(values);
    }
    g_free(icon);
}

static void report_html_details_key_value(ReportContext * ctx, gchar *key, gchar *value, gsize longest_key)
{
    gchar **values;
    gint i, mc;

    gboolean highlight = key_is_highlighted(key);
    gchar *tag = key_mi_tag(key);
    gchar *icon = tag ? (gchar*)g_hash_table_lookup(ctx->icon_refs, tag) : NULL;
    g_free(tag);
    /* icon from the table is const, so can be re-used without free */
    if (icon) {
        gchar *icon_class = icon_name_css_id(icon);
        icon = g_strdup_printf("<img class=\"%s\"/>", icon_class);
        g_free(icon_class);
    } else
        icon = g_strdup("");

    gchar *name = (gchar*)key_get_name(key);

    if (columns == 2) {
      g_string_append_printf(ctx->output, "<tr%s><td class=\"icon\">%s</td><td class=\"field\">%s</td>"
                                    "<td class=\"value\">%s</td></tr>\n",
                                    highlight ? " class=\"hilight\"" : "",
                                    icon, name, value);
    } else {
      values = g_strsplit(value, "|", cols);
      mc = g_strv_length(values) - 1;

      g_string_append_printf(ctx->output, "\n<tr%s>\n<td class=\"icon\">%s</td><td class=\"field\">%s</td>", highlight ? " class=\"hilight\"" : "", icon, name);

      for (i = cols-2; i >= 0; i--) {
        g_string_append_printf(ctx->output, "<td class=\"value\">%s</td>",
                                       (i<=mc)?values[i]:"");
      }

      g_string_append_printf(ctx->output, "</tr>\n");

      g_strfreev(values);
    }
    g_free(icon);
}

static void report_text_header(ReportContext * ctx)
{
    g_string_truncate(ctx->output, 0);
}

static void report_text_footer(ReportContext * ctx)
{
}

static void report_text_title(ReportContext * ctx, gchar * text)
{
    g_autofree char *rule = g_strnfill(strlen(text), '*');
    g_string_append_printf(ctx->output, "\n%s\n%s\n\n", text, rule);
}

static void report_text_subtitle(ReportContext * ctx, gchar * text)
{
    g_autofree char *rule = g_strnfill(strlen(text), '-');
    g_string_append_printf(ctx->output, "\n%s\n%s\n\n", text, rule);
}

static void report_text_subsubtitle(ReportContext * ctx, gchar * text)
{
    gchar indent[10] = "   ";
    if (!ctx->in_details)
        indent[0] = 0;
    g_string_append_printf(ctx->output, "%s-%s-\n", indent, text);
}

static void report_text_key_value(ReportContext * ctx, gchar *key, gchar *value, gsize longest_key)
{
    gint columns = report_get_visible_columns(ctx);
    gchar **values;
    gint i, mc, field_width = MAX(10, longest_key);
    gchar indent[10] = "      ";
    if (!ctx->in_details)
        indent[0] = 0;
    gchar field_spacer[51];
    for(i = 0; i < 50; i++)
        field_spacer[i] = ' ';
    field_width = MIN(50, field_width);
    field_spacer[field_width] = 0;

    if (!value)
        value = "";
    gboolean highlight = key_is_highlighted(key);
    gboolean multiline = (strlen(value) && strchr(value, '\n'));
    const gchar *name = key_get_name(key);
    if (!name)
        name = "";
    gchar *pf = g_strdup_printf("%s%s", indent, highlight ? "* " : "  ");
    gchar *rjname = g_strdup(field_spacer);
    gchar *short_name = g_strndup(name, strlen(rjname));
    strcpy(rjname + strlen(rjname) - strlen(short_name), short_name);

    if (columns == 2 || ctx->in_details) {
      if (strlen(value)) {
          if (multiline) {
              gchar **lines = g_strsplit(value, "\n", 0);
              for(i=0; lines[i]; i++) {
                  if (i == 0)
                      g_string_append_printf(ctx->output, "%s%s : %s\n", pf, rjname, lines[i]);
                  else
                      g_string_append_printf(ctx->output, "%s%s   %s\n", pf, field_spacer, lines[i]);
              }
              g_strfreev(lines);
          } else {
              g_string_append_printf(ctx->output, "%s%s : %s\n", pf, rjname, value);
          }
      } else
          g_string_append_printf(ctx->output, "%s%s\n", pf, rjname);
    } else {
      values = g_strsplit(value, "|", columns);
      mc = g_strv_length(values) - 1;

      g_string_append_printf(ctx->output, "%s%s", pf, rjname);

      for (i = mc; i >= 0; i--) {
        g_string_append_printf(ctx->output, "\t%s",
                                       values[i]);
      }

      g_string_append_printf(ctx->output, "\n");

      g_strfreev(values);
    }
    g_free(pf);
    g_free(short_name);
    g_free(rjname);
}

static void
report_create_inner_from_module_list(ReportContext * ctx, GSList * modules)
{
    int t=params.create_report;
    params.create_report=1;

    for (; modules; modules = modules->next) {
	ShellModule *module = (ShellModule *) modules->data;
	GSList *entries;

	if (!params.gui_running && !params.quiet)
	    fprintf(stderr, "\033[40;32m%s\033[0m\n", module->name);

	report_title(ctx, module->name);

	for (entries = module->entries; entries; entries = entries->next) {
	    ShellModuleEntry *entry = (ShellModuleEntry *) entries->data;
            if (entry->flags & MODULE_FLAG_HIDE) continue;

	    if (!params.gui_running && !params.quiet)
		fprintf(stderr, "\033[2K\033[40;32;1m %s\033[0m\n", entry->name);

            if (entry->icon_file){
                cache_icon(ctx, entry->icon_file);
	    }

	    ctx->entry = entry;
	    report_subtitle(ctx, entry->name);
	    //Rescan Boots - filter for reports
            if (params.gui_running && (entry->flags & MODULE_FLAG_BENCHMARK)) {
                report_table(ctx, module_entry_function(entry));
            } else if (strstr(entry->icon_file,"boot")) {
		entry->scan_func(TRUE);
	        report_table(ctx, module_entry_function(entry));
	    //Filter benchmarkresults for reports
	    } else if (!params.force_all_details && (entry->flags & MODULE_FLAG_BENCHMARK)) {
	        int i=params.max_bench_results;
	        if(params.max_bench_results!=0) params.max_bench_results=25;
		entry->scan_func(FALSE);
	        report_table(ctx, module_entry_function(entry));
		params.max_bench_results=i;
	    } else {
	        module_entry_scan(entry);
	        report_table(ctx, module_entry_function(entry));
	    }
	}
    }

    params.create_report=t;
}

void report_module_list_free(GSList * modules)
{
    GSList *m;

    for (m = modules; m; m = m->next) {
	ShellModule *module = (ShellModule *) m->data;

	g_free(module->name);
	g_slist_free(module->entries);
        g_free(module);
    }

    g_slist_free(modules);
}

ReportContext *report_context_html_new()
{
    ReportContext *ctx;

    ctx = g_new0(ReportContext, 1);
    ctx->header = report_html_header;
    ctx->footer = report_html_footer;
    ctx->title = report_html_title;
    ctx->subtitle = report_html_subtitle;
    ctx->subsubtitle = report_html_subsubtitle;
    ctx->keyvalue = report_html_key_value;

    ctx->details_start = report_html_details_start;
    ctx->details_section = report_html_details_subsubtitle;
    ctx->details_keyvalue = report_html_details_key_value;
    ctx->details_end = report_html_details_end;

    ctx->output = g_string_sized_new(8192);
    ctx->format = REPORT_FORMAT_HTML;

    ctx->column_titles = g_hash_table_new_full(g_str_hash, g_str_equal,
                                               g_free, g_free);
    ctx->first_sub_table = TRUE;
    ctx->first_table = TRUE;

    ctx->icon_data = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);

    return ctx;
}

ReportContext *report_context_text_new()
{
    ReportContext *ctx;

    ctx = g_new0(ReportContext, 1);
    ctx->header = report_text_header;
    ctx->footer = report_text_footer;
    ctx->title = report_text_title;
    ctx->subtitle = report_text_subtitle;
    ctx->subsubtitle = report_text_subsubtitle;
    ctx->keyvalue = report_text_key_value;

    ctx->details_start = report_text_key_value;
    ctx->details_section = report_text_subsubtitle;
    ctx->details_keyvalue = report_text_key_value;
    ctx->details_end = report_text_footer; /* nothing */

    ctx->output = g_string_sized_new(8192);
    ctx->format = REPORT_FORMAT_TEXT;

    ctx->column_titles = g_hash_table_new_full(g_str_hash, g_str_equal,
                                               g_free, g_free);
    ctx->first_table = TRUE;
    ctx->first_sub_table = TRUE;

    return ctx;
}

ReportContext *report_context_shell_new()
{
    ReportContext *ctx;

    ctx = g_new0(ReportContext, 1);
    ctx->header = report_text_header;
    ctx->footer = report_text_footer;

    ctx->title = report_text_title;
    ctx->subtitle = report_text_subtitle;
    /* special format handled in report_table(),
     * doesn't need the others. */

    ctx->output = g_string_sized_new(8192);
    ctx->format = REPORT_FORMAT_SHELL;

    ctx->column_titles = g_hash_table_new_full(g_str_hash, g_str_equal,
                                               g_free, g_free);
    ctx->first_table = TRUE;
    ctx->first_sub_table = TRUE;

    return ctx;
}

void report_context_free(ReportContext * ctx)
{
    g_hash_table_destroy(ctx->column_titles);
    if(ctx->icon_refs)
        g_hash_table_destroy(ctx->icon_refs);
    if(ctx->icon_data)
        g_hash_table_destroy(ctx->icon_data);
    if (ctx->output)
        g_string_free(ctx->output, TRUE);
    g_free(ctx);
}

void report_create_from_module_list(ReportContext * ctx, GSList * modules)
{
    int previous_format = params.fmt_opts;
    params.fmt_opts = ctx->format == REPORT_FORMAT_HTML ? FMT_OPT_HTML : FMT_OPT_NONE;

    report_header(ctx);

    report_create_inner_from_module_list(ctx, modules);


    report_footer(ctx);
    params.fmt_opts = previous_format;
}

gchar *report_create_from_module_list_format(GSList * modules,
					     ReportFormat format)
{
    if ((guint)format >= N_REPORT_FORMAT)
        return NULL;

    ReportContext *ctx = file_types[format].create();
    gchar *retval;
    report_create_from_module_list(ctx, modules);
    retval = g_string_free(g_steal_pointer(&ctx->output), FALSE);

    report_context_free(ctx);

    return retval;
}

typedef struct {
    AdwDialog *dialog;
    AdwComboRow *format;
    GPtrArray *checks;
    GtkWidget *save;
} Picker;

typedef struct {
    GSList *modules;
    ReportFormat format;
    GFile *file;
    GError *error;
} Export;

static void export_free(gpointer data)
{
    Export *job = data;
    report_module_list_free(job->modules);
    g_clear_object(&job->file);
    g_clear_error(&job->error);
    g_free(job);
}

static void export_work(gpointer data)
{
    Export *job = data;
    g_autofree char *text = report_create_from_module_list_format(job->modules, job->format);
    if (!text) {
        g_set_error_literal(&job->error, G_IO_ERROR, G_IO_ERROR_FAILED, _("Could not generate the report"));
        return;
    }
    g_file_replace_contents(job->file, text, strlen(text), NULL, FALSE,
                            G_FILE_CREATE_PRIVATE, NULL, NULL, &job->error);
}

static void open_report(AdwToast *toast, GFile *file)
{
    g_autoptr(GtkFileLauncher) launcher = gtk_file_launcher_new(file);
    gtk_file_launcher_launch(launcher, GTK_WINDOW(shell_get_main_shell()->window), NULL, NULL, NULL);
}

static void export_done(gpointer data)
{
    Export *job = data;
    shell_action_set_enabled(HI_ACT_REPORT, TRUE);
    if (job->error) {
        AdwDialog *error = adw_alert_dialog_new(_("Could not save report"), job->error->message);
        adw_alert_dialog_add_response(ADW_ALERT_DIALOG(error), "close", _("_Close"));
        adw_dialog_present(error, shell_get_main_shell()->window);
        return;
    }
    AdwToast *toast = adw_toast_new(_("Report saved"));
    adw_toast_set_button_label(toast, _("Open"));
    g_object_set_data_full(G_OBJECT(toast), "file", g_object_ref(job->file), g_object_unref);
    g_signal_connect(toast, "button-clicked", G_CALLBACK(open_report), job->file);
    adw_toast_overlay_add_toast(ADW_TOAST_OVERLAY(shell_get_main_shell()->toasts), toast);
}

static void destination_ready(GObject *source, GAsyncResult *res, gpointer data)
{
    Export *job = data;
    job->file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, &job->error);
    if (!job->file || shell_get_main_shell()->closing) {
        if (job->error && !g_error_matches(job->error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            shell_toast(job->error->message);
        export_free(job);
        return;
    }
    shell_toast(_("Generating report…"));
    shell_action_set_enabled(HI_ACT_REPORT, FALSE);
    shell_queue(NULL, export_work, export_done, job, export_free);
}

static void save_report(GtkButton *button, Picker *picker)
{
    Export *job = g_new0(Export, 1);
    job->format = adw_combo_row_get_selected(picker->format);
    ShellModule *last = NULL, *copy = NULL;
    for (guint i = 0; i < picker->checks->len; i++) {
        GtkCheckButton *check = g_ptr_array_index(picker->checks, i);
        if (!gtk_check_button_get_active(check))
            continue;
        ShellModule *module = g_object_get_data(G_OBJECT(check), "module");
        if (module != last) {
            last = module;
            copy = g_new0(ShellModule, 1);
            copy->name = g_strdup(module->name);
            job->modules = g_slist_append(job->modules, copy);
        }
        copy->entries = g_slist_append(copy->entries, g_object_get_data(G_OBJECT(check), "entry"));
    }
    g_autoptr(GtkFileDialog) dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, _("Save Report"));
    g_autofree char *name = g_strconcat("system-information", file_types[job->format].extension, NULL);
    gtk_file_dialog_set_initial_name(dialog, name);
    adw_dialog_close(picker->dialog);
    gtk_file_dialog_save(dialog, GTK_WINDOW(shell_get_main_shell()->window), NULL, destination_ready, job);
}

static void update_save(GtkCheckButton *check, Picker *picker)
{
    for (guint i = 0; i < picker->checks->len; i++)
        if (gtk_check_button_get_active(g_ptr_array_index(picker->checks, i))) {
            gtk_widget_set_sensitive(picker->save, TRUE);
            return;
        }
    gtk_widget_set_sensitive(picker->save, FALSE);
}

static void select_entries(GtkButton *button, Picker *picker)
{
    gboolean active = !!g_object_get_data(G_OBJECT(button), "all");
    for (guint i = 0; i < picker->checks->len; i++)
        gtk_check_button_set_active(g_ptr_array_index(picker->checks, i), active);
}

static void picker_free(gpointer data)
{
    Picker *picker = data;
    g_ptr_array_unref(picker->checks);
    g_free(picker);
}

void report_dialog_show(GSList *modules, GtkWidget *parent)
{
    Picker *picker = g_new0(Picker, 1);
    picker->checks = g_ptr_array_new();
    picker->dialog = adw_dialog_new();
    g_object_set_data_full(G_OBJECT(picker->dialog), "picker", picker, picker_free);
    adw_dialog_set_title(picker->dialog, _("Generate Report"));
    adw_dialog_set_content_width(picker->dialog, 480);
    adw_dialog_set_content_height(picker->dialog, 560);
    AdwToolbarView *view = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
    AdwHeaderBar *bar = ADW_HEADER_BAR(adw_header_bar_new());
    picker->save = gtk_button_new_with_mnemonic(_("_Save…"));
    gtk_widget_add_css_class(picker->save, "suggested-action");
    g_signal_connect(picker->save, "clicked", G_CALLBACK(save_report), picker);
    adw_header_bar_pack_end(bar, picker->save);
    adw_toolbar_view_add_top_bar(view, GTK_WIDGET(bar));
    AdwPreferencesPage *page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
    AdwPreferencesGroup *options = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    picker->format = ADW_COMBO_ROW(adw_combo_row_new());
    const char *formats[] = { "HTML", _("Plain Text"), _("Shell Dump"), NULL };
    g_autoptr(GtkStringList) names = gtk_string_list_new(formats);
    adw_combo_row_set_model(picker->format, G_LIST_MODEL(names));
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(picker->format), _("Format"));
    adw_preferences_group_add(options, GTK_WIDGET(picker->format));
    adw_preferences_page_add(page, options);
    AdwPreferencesGroup *group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(group, _("Sections"));
    adw_preferences_group_set_description(group, _("Reports may contain personal data. Only existing benchmark results are included."));
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(buttons, "linked");
    gtk_widget_set_valign(buttons, GTK_ALIGN_CENTER);
    for (int i = 0; i < 2; i++) {
        GtkWidget *button = gtk_button_new_with_label(i ? _("None") : _("All"));
        g_object_set_data(G_OBJECT(button), "all", GINT_TO_POINTER(!i));
        g_signal_connect(button, "clicked", G_CALLBACK(select_entries), picker);
        gtk_box_append(GTK_BOX(buttons), button);
    }
    adw_preferences_group_set_header_suffix(group, buttons);
    for (GSList *m = modules; m; m = m->next) {
        ShellModule *module = m->data;
        AdwExpanderRow *section = ADW_EXPANDER_ROW(adw_expander_row_new());
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(section), module->name);
        adw_preferences_group_add(group, GTK_WIDGET(section));
        for (GSList *e = module->entries; e; e = e->next) {
            ShellModuleEntry *entry = e->data;
            if (entry->flags & MODULE_FLAG_HIDE)
                continue;
            GtkWidget *row = adw_action_row_new();
            adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), entry->name);
            GtkWidget *check = gtk_check_button_new();
            g_object_set_data(G_OBJECT(check), "module", module);
            g_object_set_data(G_OBJECT(check), "entry", entry);
            gtk_check_button_set_active(GTK_CHECK_BUTTON(check), TRUE);
            g_signal_connect(check, "toggled", G_CALLBACK(update_save), picker);
            g_ptr_array_add(picker->checks, check);
            adw_action_row_add_prefix(ADW_ACTION_ROW(row), check);
            adw_action_row_set_activatable_widget(ADW_ACTION_ROW(row), check);
            adw_expander_row_add_row(section, row);
        }
    }
    adw_preferences_page_add(page, group);
    adw_toolbar_view_set_content(view, GTK_WIDGET(page));
    adw_dialog_set_child(picker->dialog, GTK_WIDGET(view));
    adw_dialog_present(picker->dialog, parent);
}
