#include "fbl_settings.h"
#include "fbl_util.h"

#include <cstdio>
#include <cstring>

namespace fbl
{
    const char* const kClantagPresets[] = { nullptr, "kalolose", "kalo", "fbl" };
    const int         kClantagCount     = sizeof(kClantagPresets) / sizeof(kClantagPresets[0]);

    const char* const kTitlePresets[]   = { "KALOLOSE", "kalolose", "neverlose", "fbl" };
    const int         kTitleCount       = sizeof(kTitlePresets) / sizeof(kTitlePresets[0]);

    namespace
    {
        settings  g_settings;
        apply_fn  g_subs[8] = { nullptr };
        int       g_sub_count = 0;
        char      g_path[MAX_PATH] = { 0 };
        bool      g_loaded = false;

        const char* config_path()
        {
            if (g_path[0])
                return g_path;

            static char path[MAX_PATH] = { 0 };
            if (path[0])
                return path;

            char dir[MAX_PATH] = { 0 };
            HMODULE self = nullptr;

            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCSTR>(&config_path), &self))
            {
                GetModuleFileNameA(self, dir, MAX_PATH);
                char* slash = strrchr(dir, '\\');
                if (slash)
                    slash[1] = 0;
                else
                    dir[0] = 0;
            }

            _snprintf_s(path, sizeof(path), _TRUNCATE, "%skalolose_patch.cfg", dir);
            return path;
        }

        void clamp(settings& s)
        {
            if (s.lag_max_ticks < kMaxTicksMin) s.lag_max_ticks = kMaxTicksMin;
            if (s.lag_max_ticks > kMaxTicksMax) s.lag_max_ticks = kMaxTicksMax;

            if (s.lag_fallback < 0) s.lag_fallback = 0;
            if (s.lag_fallback > 2) s.lag_fallback = 2;

            if (s.clantag < 0) s.clantag = 0;
            if (s.clantag >= kClantagCount) s.clantag = kClantagCount - 1;

            if (s.title < 0) s.title = 0;
            if (s.title >= kTitleCount) s.title = kTitleCount - 1;
        }
    }

    settings& get()
    {
        return g_settings;
    }

    void settings_subscribe(apply_fn fn)
    {
        if (!fn)
            return;

        for (int i = 0; i < g_sub_count; ++i)
        {
            if (g_subs[i] == fn)
                return;
        }

        if (g_sub_count < static_cast<int>(sizeof(g_subs) / sizeof(g_subs[0])))
            g_subs[g_sub_count++] = fn;
    }

    void settings_apply_all()
    {
        clamp(g_settings);

        for (int i = 0; i < g_sub_count; ++i)
        {
            if (g_subs[i])
                g_subs[i]();
        }
    }

    void settings_set_path(const char* path)
    {
        if (!path)
        {
            g_path[0] = 0;
            return;
        }

        _snprintf_s(g_path, sizeof(g_path), _TRUNCATE, "%s", path);
    }

    void settings_load()
    {
        if (g_loaded)
            return;

        g_loaded = true;

        FILE* f = nullptr;
        if (fopen_s(&f, config_path(), "r") != 0 || !f)
        {
            logf("[cfg] no settings file, using defaults (%s)\n", config_path());
            return;
        }

        settings loaded = g_settings;
        char line[256] = { 0 };

        while (fgets(line, sizeof(line), f))
        {
            char key[64] = { 0 };
            int  value = 0;

            if (sscanf_s(line, "%63[^=]=%d", key, static_cast<unsigned>(sizeof(key)), &value) != 2)
                continue;

            if (!strcmp(key, "lag_engine"))          loaded.lag_engine = value != 0;
            else if (!strcmp(key, "lag_preserve"))   loaded.lag_preserve = value != 0;
            else if (!strcmp(key, "lag_skip_break")) loaded.lag_skip_break = value != 0;
            else if (!strcmp(key, "lag_steer"))      loaded.lag_steer = value != 0;
            else if (!strcmp(key, "lag_max_ticks"))  loaded.lag_max_ticks = value;
            else if (!strcmp(key, "lag_fallback"))   loaded.lag_fallback = value;
            else if (!strcmp(key, "bt_window"))      loaded.bt_native_window = value != 0;
            else if (!strcmp(key, "bt_noextrap"))    loaded.bt_no_extrap = value != 0;
            else if (!strcmp(key, "bt_fakeduck"))    loaded.bt_fakeduck = value != 0;
            else if (!strcmp(key, "def_bt"))         loaded.def_bt = value != 0;
            else if (!strcmp(key, "def_early"))      loaded.def_early = value != 0;
            else if (!strcmp(key, "clantag"))        loaded.clantag = value;
            else if (!strcmp(key, "title"))          loaded.title = value;
        }

        fclose(f);

        clamp(loaded);
        g_settings = loaded;
        logf("[cfg] loaded %s\n", config_path());
    }

    void settings_save()
    {
        FILE* f = nullptr;
        if (fopen_s(&f, config_path(), "w") != 0 || !f)
        {
            logf("[cfg] save failed: %s\n", config_path());
            return;
        }

        clamp(g_settings);

        fprintf(f, "lag_engine=%d\n",     g_settings.lag_engine ? 1 : 0);
        fprintf(f, "lag_preserve=%d\n",   g_settings.lag_preserve ? 1 : 0);
        fprintf(f, "lag_skip_break=%d\n", g_settings.lag_skip_break ? 1 : 0);
        fprintf(f, "lag_steer=%d\n",      g_settings.lag_steer ? 1 : 0);
        fprintf(f, "lag_max_ticks=%d\n",  g_settings.lag_max_ticks);
        fprintf(f, "lag_fallback=%d\n",   g_settings.lag_fallback);
        fprintf(f, "bt_window=%d\n",      g_settings.bt_native_window ? 1 : 0);
        fprintf(f, "bt_noextrap=%d\n",    g_settings.bt_no_extrap ? 1 : 0);
        fprintf(f, "bt_fakeduck=%d\n",    g_settings.bt_fakeduck ? 1 : 0);
        fprintf(f, "def_bt=%d\n",         g_settings.def_bt ? 1 : 0);
        fprintf(f, "def_early=%d\n",      g_settings.def_early ? 1 : 0);
        fprintf(f, "clantag=%d\n",        g_settings.clantag);
        fprintf(f, "title=%d\n",          g_settings.title);

        fclose(f);
    }
}
