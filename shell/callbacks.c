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
    uri_open(HI_PROJECT);
}

void cb_open_help_page(void)
{
    uri_open("https://www.hardinfo2.org/userguide#gui");
}

void cb_open_updates_page(void)
{
    GtkUriLauncher *launcher = gtk_uri_launcher_new("appstream://" HI_APP_ID);
    gtk_uri_launcher_launch(launcher, GTK_WINDOW(shell_get_main_shell()->window), NULL, NULL, NULL);
    g_object_unref(launcher);
}

void cb_report_bug(void)
{
    uri_open(HI_PROJECT "/issues");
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
        NULL
    };
    /* UFlinux: the dialog names UFlinux as the developer, so the packagers of the
     * upstream distro builds are credited in their own section instead of being
     * listed as developers of this edition. */
    static const gchar *packagers[] = {
        "Topazus (Fedora/Redhat branches)",
        "Yochananmargos (Arch+Manjaro)",
        "hosiet (Debian/Ubuntu branches)",
        "david-geiger (Mageia)",
        "Kieltux (openSUSE/SUSE branches)",
        "AngryPenguinPL (OpenMandriva)",
        "quincyf467 (Gentoo)",
        "terryn94 (PCLinuxOS)",
        "sigmanificient (NixOS+NIX packages)",
        "DidierSpaier (Slint)",
        "B. Watson (Slackbuild packages)",
        "K1ngfish3r (Clear Linux)",
        "adamthiede (Alpine branches)",
        "k0tran+glinkinvd (Alt Linux branches)",
        NULL
    };
    AdwAboutDialog *about = ADW_ABOUT_DIALOG(adw_about_dialog_new());
    adw_about_dialog_set_application_name(about, HI_APP_NAME);
    adw_about_dialog_set_application_icon(about, HI_APP_ID);
    adw_about_dialog_set_developer_name(about, "UFlinux");
    adw_about_dialog_set_version(about, VERSION);
    adw_about_dialog_set_comments(about, _("System information and benchmarks for UFlinux, based on HardInfo2."));
    adw_about_dialog_set_copyright(about, "© 2003–2023 L. A. F. Pereira\n© 2024–2026 HardInfo2 Project\n© 2026 UFlinux contributors");
    adw_about_dialog_set_license_type(about, GTK_LICENSE_GPL_2_0);
    adw_about_dialog_set_developers(about, authors);
    adw_about_dialog_add_credit_section(about, _("Packaging by:"), packagers);
    adw_about_dialog_set_website(about, HI_PROJECT);
    adw_about_dialog_set_issue_url(about, HI_PROJECT "/issues");
    adw_about_dialog_add_link(about, _("Upstream project"), "https://hardinfo2.org");
    adw_dialog_present(ADW_DIALOG(about), shell_get_main_shell()->window);
}

void cb_generate_report(void)
{
    Shell *shell = shell_get_main_shell();
    report_dialog_show(shell->modules, shell->window);
}

void cb_quit(void)
{
    shell_quit();
}
