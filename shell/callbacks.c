/*
 *    HardInfo - Displays System Information
 *    Copyright (C) 2003-2009 L. A. F. Pereira <l@tia.mat.br>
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
 *    You should received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301 USA
 */

#include <stdlib.h>
#include <gtk/gtk.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <fcntl.h>

#include "hardinfo.h"
#include "callbacks.h"
#include "iconcache.h"
#include "shellapp.h"

#include "shell.h"
#include "menu.h"
#include "report.h"
#include "syncmanager.h"
#include "uri_handler.h"

#include "config.h"

/* Path of ~/.config/hardinfo2/settings.ini, created if needed. */
static gchar *settings_open(GKeyFile *key_file)
{
    gchar *dir = g_build_filename(g_get_user_config_dir(), "hardinfo2", NULL);
    gchar *conf_path = g_build_filename(dir, "settings.ini", NULL);

    g_mkdir_with_parents(dir, 0755);
    g_key_file_load_from_file(key_file, conf_path,
                              G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS,
                              NULL);
    g_free(dir);

    return conf_path;
}

void cb_sync_manager(void)
{
    Shell *shell = shell_get_main_shell();

    sync_manager_show(shell->window);
}

void cb_sync_on_startup(gboolean setting)
{
    GKeyFile *key_file = g_key_file_new();
    gchar *conf_path = settings_open(key_file);

    g_key_file_set_boolean(key_file, "Sync", "OnStartup", setting);
    g_key_file_save_to_file(key_file, conf_path, NULL);

    g_free(conf_path);
    g_key_file_free(key_file);
}

void cb_open_web_page(void)
{
    uri_open("https://www.hardinfo2.org");
}

void cb_open_help_page(void)
{
    uri_open("https://www.hardinfo2.org/userguide#gui");
}

void cb_open_updates_page(void)
{
    gchar *cmd_line, *err = NULL, *arch = NULL, *url, *distro = NULL;
    gboolean spawned;

    cmd_line = g_strdup("sh -c 'LC_ALL=C uname -m'");
    spawned = g_spawn_command_line_sync(cmd_line, &arch, &err, NULL, NULL);
    g_free(cmd_line);
    if (!spawned || strlen(arch) < 1) {
        if (arch) g_free(arch);
        arch = g_strdup(HARDINFO2_ARCH);
    }
    if (!arch) arch = g_strdup("err");
    if (err) g_free(err);

    distro = module_call_method("computer::getOSshort");

    url = g_strconcat("https://www.hardinfo2.org/updates?ver=", VERSION,
                      "&arch=", arch, "&distro=", distro, NULL);
    g_free(arch);
    g_free(distro);

    uri_open(url);

    g_free(url);
}

void cb_report_bug(void)
{
    uri_open("https://github.com/hardinfo2/hardinfo2/issues");
}

void cb_refresh(void)
{
    shell_do_reload(TRUE);
}

void cb_about(void)
{
    static const gchar *authors[] = {
        "L. A. F. Pereira (2003-2023)",
        "hwspeedy(2024-)",
        "Burt P.",
        "Ondrej Čerman",
        "TotalCaesar659",
        "Andrey Esin",
        "Agney Lopes Roth Ferraz",
        "Stewart Adam",
        "Pascal F. Martin",
        "Julian Ospald",
        "Julien Lavergne",
        "Fernando López",
        "Piccoro Lenz McKay",
        "Alexander Münch",
        "Simon Quigley",
        "AsciiWolf",
        "George Schneeloch",
        "Mattia Rizzolo",
        "Yo",
        "jamesbond",
        "Mike Hewitt",
        "Boris Afonot",
        "Amstelchen",
        "lucascastro",
        "topazus",
        "Arondight",
        "More contributors in GitHub",
        "",
        "Based on work by:",
        "BinReloc by Hongli Lai",
        "decode-dimms by Philip Edelbrock",
        "decode-dimms by Christian Zuckschwerdt",
        "decode-dimms by Burkart Lingner",
        "x86cpucaps by Osamu Kayasono",
        "MD5 implementation by Colin Plumb",
        "SHA1 implementation by Steve Reid",
        "Blowfish implementation by Paul Kocher",
        "Raytracing benchmark by John Walker",
        "FFT benchmark by Scott Robert Ladd",
        "Vendor list based on GtkSysInfo by Pissens Sebastien",
        "DMI support based on code by Stewart Adam",
        "SCSI support based on code by Pascal F. Martin",
        "OpenGL code by Zack Rusin,David Reveman,Peter Nilsson",
        "Vulkan code by Collabora Ltd",
        "",
        "Translated by:",
        "Yunji Lee (Korean)",
        "Temuri Doghonadze (Georgian)",
        "Paulo Giovanni Pereira (Brazilian)",
        "Sergey Rodin (Russian)",
        "Sabri Ünal (Tyrkish)",
        "theHacker (German)",
        "micrococo (Spanish)",
        "hugok79 (Portuguese)",
        "ViBE (Hungarian)",
        "hwspeedy (Danish)",
        "tutralex (Russian)",
        "thiagodalsoto (Brazilian)",
        "serkan-maker (Turkish)",
        "yetist,ReVe1uv,Arondight (Chinese)",
        "yolateng0 (France)",
        "EkaterinePapava (Georgian)",
        "yeager (Swedish)",
        "cappelikan (Ukrainian)",
        "",
        "Artwork by:",
        "Jakub Szypulka",
        "Tango Project",
        "The GNOME Project",
        "epicbard",
        "Roundicons",
        "ansimuz",
        "siqueegee",
        "Rawdanitsu",
        "Larry Ewing",
        "2x910",
        "tutralex",
        "",
        "Packaging by:",
        "Topazus (Fedora/Redhat branches)",
        "Yochananmargos (Arch+Manjaro)",
        "hosiet (Debian/Ubuntu branches)",
        "david-geiger (Mageia)",
        "Kieltux (Opensuse/Suse branches)",
        "AngryPenguinPL (OpenMandriva)",
        "quincyf467 (Gentoo)",
        "terryn94 (PCLinuxOS)",
        "sigmanificient (NixOS+NIX packages)",
        "DidierSpaier (Slint)",
        "B. Watson (Slackbuild packages)",
        "K1ngfish3r (Clear Linux)",
        "adamthiede (Alpine branches)",
        "k0tran+glinkinvd (Alt Linux branches)",
        "",
        NULL
    };
    gchar *path;
    unsigned int latest_ver = 0, u1 = 0, u2 = 0, u3 = 0, a1 = 0, a2 = 0, a3 = 0, app_ver = 0;
    int fd = -1;
    Shell *shell = shell_get_main_shell();
    GtkWidget *about;
    gchar *copyright;
    gchar *version;
    gboolean version_allocated = FALSE;

    about = gtk_about_dialog_new();
    gtk_window_set_transient_for(GTK_WINDOW(about), GTK_WINDOW(shell->window));
    gtk_window_set_modal(GTK_WINDOW(about), TRUE);

    gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(about), "Hardinfo2");

    copyright = g_strdup_printf("Copyright \302\251 2003-2023 L. A. F. Pereira\n"
                                "Copyright \302\251 2024-%d Hardinfo2 Project",
                                RELEASE_YEAR);

    path = g_build_filename(g_get_user_config_dir(), "hardinfo2",
                            "blobs-update-version.json", NULL);
    fd = open(path, O_RDONLY);
    if (fd >= 0) {
        char *buf = NULL;
        struct stat st;
        stat(path, &st);
        if (st.st_size > 0) {
            buf = g_malloc(st.st_size + 1);
            if (buf) {
                int i = read(fd, buf, st.st_size);
                if (i > 0) {
                    buf[i] = 0;
                    char *s = strstr(buf, "\"latest-program-version\"");
                    if (s && sscanf(s, "\"latest-program-version\":\"%u.%u.%u\"",
                                    &u1, &u2, &u3) == 3)
                        latest_ver = u1 * 10000 + u2 * 100 + u3;
                }
            }
            g_free(buf);
        }
        close(fd);
    }
    g_free(path);
    if (sscanf(VERSION, "%u.%u.%u", &a1, &a2, &a3) == 3)
        app_ver = a1 * 10000 + a2 * 100 + a3;
    if (app_ver && (latest_ver > app_ver)) {
        version = g_strdup_printf("%s (Update available: %u.%u.%u)", VERSION, u1, u2, u3);
        version_allocated = TRUE;
    } else {
        version = (gchar *)VERSION;
    }

    gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(about), version);
    gtk_about_dialog_set_copyright(GTK_ABOUT_DIALOG(about), copyright);
    gtk_about_dialog_set_comments(GTK_ABOUT_DIALOG(about),
                                  _("System Information and Benchmark"));

    GdkPaintable *logo = icon_cache_get_paintable_at_size("hardinfo2.svg", 144, 144);
    if (logo) {
        gtk_about_dialog_set_logo(GTK_ABOUT_DIALOG(about), logo);
        g_object_unref(logo);
    }

    gtk_about_dialog_set_license(GTK_ABOUT_DIALOG(about),
				 _("HardInfo2 is free software; you can redistribute it and/or modify "
				 "it under the terms of the GNU General Public License as published by "
				 "the Free Software Foundation, version 2 or later.\n\n"
				 "This program is distributed in the hope that it will be useful, "
				 "but WITHOUT ANY WARRANTY; without even the implied warranty of "
				 "MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the "
				 "GNU General Public License for more details.\n\n"
				 "You should have received a copy of the GNU General Public License "
				 "along with this program; if not, write to the Free Software "
				 "Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301 USA"));
    gtk_about_dialog_set_wrap_license(GTK_ABOUT_DIALOG(about), TRUE);

    gtk_about_dialog_set_authors(GTK_ABOUT_DIALOG(about), authors);

    shell_run_dialog(about);

    g_free(copyright);
    if (version_allocated)
        g_free(version);
}

void cb_generate_report(void)
{
    Shell *shell = shell_get_main_shell();
    gboolean btn_refresh = shell_action_get_enabled(HI_ACT_REFRESH);
    gboolean btn_copy = shell_action_get_enabled(HI_ACT_COPY);

    report_dialog_show(shell->tree->items, shell->window);

    shell_action_set_enabled(HI_ACT_REFRESH, btn_refresh);
    shell_action_set_enabled(HI_ACT_COPY, btn_copy);
}

void cb_quit(void)
{
    shell_quit();
}
