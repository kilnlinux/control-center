#include "backends/kiln.h"
#include "backends/pacman.h"
#include "backends/updates.h"
#include "system/autostart.h"
#include "system/procmem.h"
#include "system/sysinfo.h"
#include "utils/util.h"
#include <glib/gstdio.h>
#include <string.h>

static void test_os_release(void)
{
    KcOsRelease os;
    kc_os_release_parse("NAME=\"Kiln Linux\"\nPRETTY_NAME='Kiln Linux (beta)'\n# c\n"
                        "BUILD_ID=rolling\nLOGO=kiln-logo\nBAD LINE\n", &os);
    g_assert_cmpstr(os.name, ==, "Kiln Linux");
    g_assert_cmpstr(os.pretty_name, ==, "Kiln Linux (beta)");
    g_assert_cmpstr(os.version, ==, "rolling");
    g_assert_cmpstr(os.logo, ==, "kiln-logo");
    kc_os_release_clear(&os);

    kc_os_release_parse("VERSION_ID=0.1\nBUILD_ID=x\n", &os);
    g_assert_cmpstr(os.version, ==, "0.1");
    g_assert_null(os.name);
    kc_os_release_clear(&os);
    kc_os_release_parse(NULL, &os);
    g_assert_null(os.version);
}

static void test_meminfo(void)
{
    KcMemInfo m;
    g_assert_true(kc_meminfo_parse("MemTotal:  2048 kB\nMemFree: 1 kB\nMemAvailable: 1024 kB\n"
                                   "SwapTotal: 512 kB\nSwapFree: 256 kB\n", &m));
    g_assert_cmpuint(m.total, ==, 2048 * 1024);
    g_assert_cmpuint(m.available, ==, 1024 * 1024);
    g_assert_cmpuint(m.swap_free, ==, 256 * 1024);
    g_assert_false(kc_meminfo_parse("MemTotal: 1 kB\n", &m));
    g_assert_false(kc_meminfo_parse(NULL, &m));
}

static void test_zram(void)
{
    KcZram z = {0};
    g_assert_true(kc_zram_parse_mm_stat("  4096   1024   2048 0 2048 0 0 0 0", &z));
    g_assert_cmpuint(z.orig, ==, 4096);
    g_assert_cmpuint(z.compr, ==, 1024);
    g_assert_cmpuint(z.used, ==, 2048);
    g_assert_false(kc_zram_parse_mm_stat("12 x", &z));
    g_autofree char *a = kc_bracketed("lzo lzo-rle [zstd] lz4");
    g_assert_cmpstr(a, ==, "zstd");
    g_assert_null(kc_bracketed("zstd"));
}

static void test_cpu_pci(void)
{
    g_autofree char *cpu = kc_cpu_model("processor\t: 0\nmodel name\t:  Intel(R) Core(TM) i5  \nflags: x\n");
    g_assert_cmpstr(cpu, ==, "Intel(R) Core(TM) i5");
    g_assert_null(kc_cpu_model("processor: 0\n"));

    const char *ids = "# comment\n1002  AMD\n\t1234  Old\n8086  Intel Corporation\n"
                      "\t0046  Core Processor Integrated Graphics\n\t\t0001 0002  Sub\n# note\n"
                      "\t9a49  TigerLake-LP GT2 [Iris Xe Graphics]\n8087  Intel Other\n\t9a49  Wrong\n";
    g_autofree char *a = kc_pci_name(ids, 0x8086, 0x9a49);
    g_assert_cmpstr(a, ==, "Intel Corporation TigerLake-LP GT2 [Iris Xe Graphics]");
    g_autofree char *b = kc_pci_name(ids, 0x8086, 0xffff);
    g_assert_cmpstr(b, ==, "Intel Corporation device ffff");
    g_assert_null(kc_pci_name(ids, 0x10de, 1));
    g_assert_null(kc_pci_name(NULL, 0x8086, 1));
}

static void test_duration(void)
{
    g_autofree char *a = kc_format_duration(59);
    g_autofree char *b = kc_format_duration(3 * 3600 + 120);
    g_autofree char *c = kc_format_duration(86400 + 7200);
    g_assert_cmpstr(a, ==, "0 min");
    g_assert_cmpstr(b, ==, "3 h 2 min");
    g_assert_cmpstr(c, ==, "1 day, 2 h");
}

static void test_smaps(void)
{
    g_assert_cmpuint(kc_smaps_pss("Rss: 900 kB\nPss:   300 kB\nPss_Anon: 1 kB\n"), ==, 300 * 1024);
    g_assert_cmpuint(kc_smaps_pss(""), ==, 0);
    g_assert_cmpuint(kc_smaps_pss(NULL), ==, 0);
    g_autofree char *a = kc_process_name("/usr/lib/firefox/firefox", "Isolated Web Co");
    g_autofree char *b = kc_process_name("/usr/bin/python3.13", "blueman-applet");
    g_autofree char *c = kc_process_name("/usr/bin/xfwm4 (deleted)", "xfwm4");
    g_autofree char *d = kc_process_name(NULL, "kthread");
    g_assert_cmpstr(a, ==, "firefox");
    g_assert_cmpstr(b, ==, "blueman-applet");
    g_assert_cmpstr(c, ==, "xfwm4");
    g_assert_cmpstr(d, ==, "kthread");
    g_autofree char *e = kc_process_name("/usr/bin/shotwell", "shotwell-x");
    g_assert_cmpstr(e, ==, "shotwell");
    g_autofree char *f = kc_process_name("/home/u/.local/share/claude/versions/2.1.3", "claude");
    g_assert_cmpstr(f, ==, "claude");
    g_autoptr(GPtrArray) apps = kc_app_memory_scan();  /* at least this test process */
    g_assert_cmpuint(apps->len, >, 0);
}

static void test_names(void)
{
    g_assert_true(kc_valid_package_name("libreoffice-fresh"));
    g_assert_true(kc_valid_package_name("gtk+3"));
    g_assert_false(kc_valid_package_name("-Syu"));
    g_assert_false(kc_valid_package_name(".x"));
    g_assert_false(kc_valid_package_name("a b"));
    g_assert_false(kc_valid_package_name(""));
    g_assert_true(kc_profile_name_valid("dev_2-x"));
    g_assert_false(kc_profile_name_valid("Dev"));
    g_assert_false(kc_profile_name_valid("../x"));
    g_assert_false(kc_profile_name_valid(""));
}

static void test_kiln_toml(void)
{
    g_autofree char *a = kc_toml_profile_description(
        "[profile]\nname = \"x\"\ndescription = \"Say \\\"hi\\\"\" # c\n[packages]\ndescription='no'\n");
    g_assert_cmpstr(a, ==, "Say \"hi\"");
    g_autofree char *b = kc_toml_profile_description("[profile]\ndescription='lit\\n'\n");
    g_assert_cmpstr(b, ==, "lit\\n");
    g_assert_null(kc_toml_profile_description("[packages]\ndescription = \"x\"\n"));
    g_assert_null(kc_toml_profile_description("[profile]\ndescription = \"open\n"));

    g_autoptr(GPtrArray) names = kc_state_active_names(
        "[profiles.core]\nmanaged=[]\n[profiles.\"xfce\"]\n[profiles.Bad]\n[other]\n");
    g_assert_cmpuint(names->len, ==, 2);
    g_assert_cmpstr(names->pdata[0], ==, "core");
    g_assert_cmpstr(names->pdata[1], ==, "xfce");
}

static void write_file(const char *dir, const char *file, const char *text)
{
    g_autofree char *p = g_build_filename(dir, file, NULL);
    g_assert_true(g_file_set_contents(p, text, -1, NULL));
}

static void test_kiln_profiles(void)
{
    g_autofree char *root = g_dir_make_tmp("kc-test-XXXXXX", NULL);
    g_autofree char *user = g_build_filename(root, "user", NULL);
    g_autofree char *sys = g_build_filename(root, "sys", NULL);
    g_mkdir(user, 0755);
    g_mkdir(sys, 0755);
    write_file(user, "dev.toml", "[profile]\nname='dev'\ndescription = \"mine\"\n");
    write_file(sys, "dev.toml", "[profile]\nname='dev'\ndescription = \"shipped\"\n");
    write_file(sys, "apps.toml", "[profile]\nname='apps'\n");
    write_file(sys, "Bad.toml", "");
    write_file(sys, "notes.txt", "");
    const char *dirs[] = {user, sys, NULL};

    g_autoptr(GPtrArray) ps = kc_kiln_profiles_in(dirs, "[profiles.apps]\n");
    g_assert_cmpuint(ps->len, ==, 2);
    KcProfile *apps = ps->pdata[0], *dev = ps->pdata[1];
    g_assert_cmpstr(apps->name, ==, "apps");
    g_assert_true(apps->active);
    g_assert_null(apps->description);
    g_assert_cmpstr(dev->description, ==, "mine");
    g_assert_false(dev->active);

    g_auto(GStrv) apply = kc_kiln_apply_argv(dev);
    g_assert_cmpstr(apply[0], ==, "pkexec");
    g_assert_cmpstr(apply[3], ==, dev->path);
    g_auto(GStrv) rm = kc_kiln_remove_argv(dev);
    g_assert_cmpstr(rm[3], ==, "dev");
    KcProfile dash = {.name = (char *)"-x", .path = dev->path};
    g_assert_null(kc_kiln_remove_argv(&dash));
    KcProfile evil = {.name = (char *)"../x", .path = dev->path};
    g_assert_null(kc_kiln_apply_argv(&evil));
    g_assert_null(kc_kiln_remove_argv(&evil));
    KcProfile relative = {.name = (char *)"dev", .path = (char *)"dev.toml"};
    g_assert_null(kc_kiln_apply_argv(&relative));

    g_autoptr(GPtrArray) none = kc_kiln_profiles_in(dirs, NULL);
    g_assert_false(((KcProfile *)none->pdata[0])->active);
}

static void test_pacman(void)
{
    g_autoptr(GPtrArray) up = kc_parse_update_lines("linux 6.1-1 -> 6.2-1\nnoise\nfoo-bar 1 -> 2\n");
    g_assert_cmpuint(up->len, ==, 2);
    g_assert_cmpstr(up->pdata[1], ==, "foo-bar");

    g_autoptr(GPtrArray) pk = kc_parse_package_list("a\n -bad\n\nb \n");
    g_assert_cmpuint(pk->len, ==, 2);
    g_auto(GStrv) argv = kc_pacman_remove_argv(pk);
    g_assert_cmpstr(argv[4], ==, "--");
    g_assert_cmpstr(argv[5], ==, "a");
    g_assert_cmpstr(argv[6], ==, "b");
    g_assert_null(argv[7]);

    g_autoptr(GPtrArray) bad = g_ptr_array_new();
    g_assert_null(kc_pacman_remove_argv(bad));
    g_ptr_array_add(bad, (char *)"--root=/");
    g_assert_null(kc_pacman_remove_argv(bad));
}

static void test_autostart(void)
{
    g_autofree char *root = g_dir_make_tmp("kc-auto-XXXXXX", NULL);
    g_autofree char *user = g_build_filename(root, "user", NULL);
    g_autofree char *sys = g_build_filename(root, "sys", NULL);
    g_mkdir(sys, 0755);
    write_file(sys, "nm.desktop", "[Desktop Entry]\nName=Network\nExec=env A=1 /usr/bin/nm-applet --x\n");
    write_file(sys, "gnome.desktop", "[Desktop Entry]\nName=G\nExec=g\nOnlyShowIn=GNOME;\n");
    write_file(sys, "notx.desktop", "[Desktop Entry]\nName=N\nExec=n\nNotShowIn=XFCE;\n");
    write_file(sys, "gone.desktop", "[Desktop Entry]\nName=Gone\nExec=g\nHidden=true\n");
    write_file(sys, "both.desktop", "[Desktop Entry]\nName=Both\nExec=b\nOnlyShowIn=GNOME;XFCE;\n");
    write_file(sys, "off.desktop", "[Desktop Entry]\nName=Off\nExec=o\nX-GNOME-Autostart-enabled=false\n");
    const char *dirs[] = {sys, NULL};

    g_autoptr(GPtrArray) list = kc_autostart_list_in(user, dirs, "XFCE");
    g_assert_cmpuint(list->len, ==, 3);  /* Both, Network, Off */
    KcAutostart *nm = list->pdata[1], *off = list->pdata[2];
    g_assert_cmpstr(nm->name, ==, "Network");
    g_assert_cmpstr(nm->program, ==, "nm-applet");
    g_assert_true(nm->enabled);
    g_assert_false(off->enabled);

    /* Off, then on again: the user copy carries the setting, the system file is untouched. */
    g_assert_true(kc_autostart_set_in(user, nm, FALSE, NULL));
    g_autoptr(GPtrArray) after = kc_autostart_list_in(user, dirs, "XFCE");
    g_assert_false(((KcAutostart *)after->pdata[1])->enabled);
    g_assert_true(kc_autostart_set_in(user, after->pdata[1], TRUE, NULL));
    g_assert_true(kc_autostart_set_in(user, off, TRUE, NULL));
    g_autoptr(GPtrArray) again = kc_autostart_list_in(user, dirs, "XFCE");
    g_assert_true(((KcAutostart *)again->pdata[1])->enabled);
    g_assert_true(((KcAutostart *)again->pdata[2])->enabled);
    g_autofree char *sys_nm = g_build_filename(sys, "nm.desktop", NULL);
    g_autofree char *orig = kc_read_file(sys_nm);
    g_assert_null(strstr(orig, "Hidden"));

    g_assert_true(kc_comm_matches("xfce4-power-man", "xfce4-power-manager"));
    g_assert_false(kc_comm_matches("xfce4-panel", "xfce4-power-manager"));
    g_assert_false(kc_comm_matches("xfce4-power-manager-settings", "xfce4-power-manager"));
    g_assert_true(kc_comm_matches("nm-applet", "nm-applet"));
    g_assert_false(kc_comm_matches("x", ""));
}

static void test_updates(void)
{
    KcUpdates *u = kc_updates_parse(
        "kiln-center 0.2.0-1 available (installed 0.1.0-1): https://github.com/kilnlinux/control-center/releases/latest\n"
        "Kiln Linux release available: v0.2.0\n"
        "https://github.com/kilnlinux/Kiln-Linux/releases/latest\n"
        "Kiln Linux source changes available: https://github.com/kilnlinux/Kiln-Linux/commits/main\n"
        "Distro release checks do not reinstall or replace the running system.\n");
    g_assert_cmpuint(u->packages->len, ==, 1);
    g_assert_cmpstr(u->packages->pdata[0], ==, "kiln-center 0.2.0-1");
    g_assert_cmpstr(u->release, ==, "v0.2.0");
    g_assert_true(kc_updates_any(u));
    kc_updates_free(u);

    u = kc_updates_parse("Kiln packages: up to date\nKiln Linux source changes available: x\n");
    g_assert_false(kc_updates_any(u));
    kc_updates_free(u);
    kc_updates_free(NULL);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/sysinfo/os-release", test_os_release);
    g_test_add_func("/sysinfo/meminfo", test_meminfo);
    g_test_add_func("/sysinfo/zram", test_zram);
    g_test_add_func("/sysinfo/cpu-pci", test_cpu_pci);
    g_test_add_func("/sysinfo/duration", test_duration);
    g_test_add_func("/procmem/smaps", test_smaps);
    g_test_add_func("/names", test_names);
    g_test_add_func("/kiln/toml", test_kiln_toml);
    g_test_add_func("/kiln/profiles", test_kiln_profiles);
    g_test_add_func("/pacman/parse", test_pacman);
    g_test_add_func("/autostart", test_autostart);
    g_test_add_func("/updates", test_updates);
    return g_test_run();
}
