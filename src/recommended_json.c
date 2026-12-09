#include "recommended_json.h"

#include "jparse.h"
#include "revcheck.h"
#include "script.h"
#include "utility.h"

#include <string.h>

typedef struct RecommendedJsonEntry
{
    char* rom_name;
    struct ScriptRecommendedSettings settings;
    struct ScriptRecommendedSetting* entries;
    struct RecommendedJsonEntry* next;
} RecommendedJsonEntry;

// Filenames from listfiles, loaded lazily on first lookup. Entries are
// blanked once parsed so each file is only read once per session.
typedef struct RecommendedJsonNameList
{
    char** names;
    size_t count;
    size_t capacity;
    bool loaded;
} RecommendedJsonNameList;

static RecommendedJsonEntry* data_registry = NULL;
static RecommendedJsonEntry* bundle_registry = NULL;
static RecommendedJsonNameList data_names = {.loaded = false};
static RecommendedJsonNameList bundle_names = {.loaded = false};

static preferences_bitfield_t pref_bit_from_name(const char* name)
{
    int i = 0;
#define PREF(x, ...)                             \
    if (!strcmp(name, #x))                       \
        return ((preferences_bitfield_t)1 << i); \
    ++i;
#include "prefs.x"
    return 0;
}

static void parse_settings_table(
    json_value table, struct ScriptRecommendedSetting** out_entries, int* out_count,
    int* out_capacity
)
{
    if (table.type != kJSONTable)
        return;

    JsonObject* obj = table.data.tableval;
    for (size_t i = 0; i < obj->n; ++i)
    {
        const char* key = obj->data[i].key;
        preferences_bitfield_t bit = pref_bit_from_name(key);
        if (!bit)
        {
            playdate->system->logToConsole("recommended_json: unknown setting \"%s\"", key);
            continue;
        }

        json_value val = obj->data[i].value;
        if (val.type != kJSONInteger)
        {
            playdate->system->logToConsole(
                "recommended_json: setting \"%s\" value is not an integer, skipping", key
            );
            continue;
        }

        int value = val.data.intval;

        int existing = -1;
        for (int j = 0; j < *out_count; ++j)
        {
            if ((*out_entries)[j].bit == bit)
            {
                existing = j;
                break;
            }
        }

        if (existing >= 0)
        {
            (*out_entries)[existing].value = value;
        }
        else
        {
            if (*out_count >= *out_capacity)
            {
                *out_capacity = *out_capacity ? *out_capacity * 2 : 8;
                *out_entries = cb_realloc(
                    *out_entries, sizeof(struct ScriptRecommendedSetting) * *out_capacity
                );
            }

            (*out_entries)[*out_count].bit = bit;
            (*out_entries)[*out_count].value = value;
            ++(*out_count);
        }
    }
}

static void parse_one_json(const char* path_arg, FileOptions fopts, RecommendedJsonEntry** registry)
{
    // Strip trailing .gz - parse_json auto-detects .json.gz from .json paths
    size_t plen = strlen(path_arg);
    char json_path_buf[256];
    const char* path;
    if (plen > 3 && !strcasecmp(path_arg + plen - 3, ".gz"))
    {
        memcpy(json_path_buf, path_arg, plen - 3);
        json_path_buf[plen - 3] = '\0';
        path = json_path_buf;
    }
    else
    {
        path = path_arg;
    }

    json_value j;
    if (!parse_json(path, &j, fopts))
    {
        playdate->system->logToConsole("recommended_json: failed to parse \"%s\"", path);
        return;
    }

    if (j.type != kJSONTable)
    {
        playdate->system->logToConsole("recommended_json: not a table \"%s\"", path);
        free_json_data(j);
        return;
    }

    JsonObject* obj = j.data.tableval;

    char* message = NULL;
    struct ScriptRecommendedSetting* entries = NULL;
    int count = 0;
    int capacity = 0;

    for (size_t i = 0; i < obj->n; ++i)
    {
        const char* key = obj->data[i].key;
        json_value val = obj->data[i].value;

        if (!strcmp(key, "message"))
        {
            if (val.type == kJSONString)
                message = cb_strdup(val.data.stringval);
        }
        else if (!strcmp(key, "settings"))
        {
            parse_settings_table(val, &entries, &count, &capacity);
        }
        else if (!strcmp(key, "settings_A") && pd_rev == PD_REV_A)
        {
            parse_settings_table(val, &entries, &count, &capacity);
        }
        else if (!strcmp(key, "settings_B") && pd_rev == PD_REV_B)
        {
            parse_settings_table(val, &entries, &count, &capacity);
        }
    }

    free_json_data(j);

    if (count == 0)
    {
        playdate->system->logToConsole("recommended_json: no valid settings in \"%s\"", path);
        cb_free(message);
        cb_free(entries);
        return;
    }

    entries = cb_realloc(entries, sizeof(struct ScriptRecommendedSetting) * (count + 1));
    entries[count] = (struct ScriptRecommendedSetting)RECOMMENDED_SETTINGS_END;

    const char* basename = strrchr(path, '/');
    if (basename)
        basename++;
    else
        basename = path;

    size_t name_len = strlen(basename);
    size_t json_ext_len = 5;  // strlen(".json")
    if (name_len <= json_ext_len)
    {
        playdate->system->logToConsole("recommended_json: filename too short \"%s\"", path);
        cb_free(message);
        cb_free(entries);
        return;
    }

    char* rom_name = cb_malloc(name_len - json_ext_len + 1);
    memcpy(rom_name, basename, name_len - json_ext_len);
    rom_name[name_len - json_ext_len] = 0;

    RecommendedJsonEntry* entry = cb_malloc(sizeof(RecommendedJsonEntry));
    entry->rom_name = rom_name;
    entry->entries = entries;
    entry->settings.message = message;
    entry->settings.settings = entries;
    entry->next = *registry;
    *registry = entry;
}

// Length of the filename minus its .json / .json.gz extension, or 0 if the
// filename is not a settings json.
static size_t json_base_len(const char* filename)
{
    size_t len = strlen(filename);
    if (len > 8 && !strcasecmp(filename + len - 8, ".json.gz"))
        return len - 8;
    if (len > 5 && !strcasecmp(filename + len - 5, ".json"))
        return len - 5;
    return 0;
}

static void collect_names_callback(const char* filename, void* ud)
{
    RecommendedJsonNameList* list = ud;
    if (!json_base_len(filename))
        return;

    if (list->count >= list->capacity)
    {
        list->capacity = list->capacity ? list->capacity * 2 : 16;
        list->names = cb_realloc(list->names, sizeof(char*) * list->capacity);
    }
    list->names[list->count++] = cb_strdup(filename);
}

static void load_names(RecommendedJsonNameList* list, const char* dir)
{
    if (list->loaded)
        return;
    list->loaded = true;
    playdate->file->listfiles(dir, collect_names_callback, list, 0);
}

static const struct ScriptRecommendedSettings* search_registry(
    RecommendedJsonEntry* registry, const char* rom_name
)
{
    if (!rom_name || !rom_name[0] || !registry)
        return NULL;

    // Exact match - highest priority
    for (RecommendedJsonEntry* e = registry; e; e = e->next)
    {
        if (!strcmp(e->rom_name, rom_name))
            return &e->settings;
    }

    // Wildcard match - lower priority
    for (RecommendedJsonEntry* e = registry; e; e = e->next)
    {
        if (wildcard_match(e->rom_name, rom_name))
            return &e->settings;
    }

    return NULL;
}

// Parse the first json in `list` whose filename matches rom_name (exactly, or
// with '@' single-char wildcards when allow_wildcard). Null on no match.
static const struct ScriptRecommendedSettings* try_load_matching_names(
    RecommendedJsonNameList* list, const char* dir, FileOptions fopts,
    RecommendedJsonEntry** registry, const char* rom_name, bool allow_wildcard
)
{
    load_names(list, dir);

    size_t rom_len = strlen(rom_name);

    for (size_t i = 0; i < list->count; ++i)
    {
        const char* name = list->names[i];
        if (!name)
            continue;  // already parsed this session

        size_t blen = json_base_len(name);
        if (!blen || blen >= 256)
            continue;

        char pattern[256];
        memcpy(pattern, name, blen);
        pattern[blen] = '\0';

        bool exact = !strcmp(pattern, rom_name);
        bool wc = allow_wildcard && !exact && blen == rom_len && wildcard_match(pattern, rom_name);
        if (!exact && !wc)
            continue;

        char* full = aprintf("%s/%s", dir, name);
        parse_one_json(full, fopts, registry);
        cb_free(full);

        cb_free(list->names[i]);
        list->names[i] = NULL;

        const struct ScriptRecommendedSettings* rec = search_registry(*registry, rom_name);
        if (rec)
            return rec;
    }

    return NULL;
}

const struct ScriptRecommendedSettings* recommended_json_lookup(const char* rom_name)
{
    if (!rom_name || !rom_name[0])
        return NULL;

    // Files parsed earlier this session
    const struct ScriptRecommendedSettings* rec = search_registry(data_registry, rom_name);
    if (rec)
        return rec;
    rec = search_registry(bundle_registry, rom_name);
    if (rec)
        return rec;

    // Highest priority: user data dir
    char* data_dir = cb_strdup(cb_gb_directory_path(CB_customSettingsPath));
    if (data_dir)
    {
        rec = try_load_matching_names(
            &data_names, data_dir, kFileReadData, &data_registry, rom_name, false
        );
        if (!rec)
            rec = try_load_matching_names(
                &data_names, data_dir, kFileReadData, &data_registry, rom_name, true
            );
        cb_free(data_dir);
        if (rec)
            return rec;
    }

    // Lower priority: shipped bundle
    rec = try_load_matching_names(
        &bundle_names, "csettings", kFileRead, &bundle_registry, rom_name, false
    );
    if (!rec)
        rec = try_load_matching_names(
            &bundle_names, "csettings", kFileRead, &bundle_registry, rom_name, true
        );
    return rec;
}

static void free_registry(RecommendedJsonEntry* registry)
{
    while (registry)
    {
        RecommendedJsonEntry* e = registry;
        registry = e->next;
        cb_free(e->rom_name);
        cb_free(e->settings.message);
        cb_free(e->entries);
        cb_free(e);
    }
}

static void free_name_list(RecommendedJsonNameList* list)
{
    for (size_t i = 0; i < list->count; ++i)
        cb_free(list->names[i]);
    cb_free(list->names);
    list->names = NULL;
    list->count = 0;
    list->capacity = 0;
    list->loaded = false;
}

void recommended_json_quit(void)
{
    free_registry(data_registry);
    data_registry = NULL;
    free_registry(bundle_registry);
    bundle_registry = NULL;
    free_name_list(&data_names);
    free_name_list(&bundle_names);
}
