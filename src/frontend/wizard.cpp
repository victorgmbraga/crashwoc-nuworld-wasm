#include "frontend/wizard.h"

#include <float.h>

#include "imgui.h"

#include "app.h"
#include "frontend/ui.h"

extern "C" {
#include "frontend/import.h"
#include "platform/androidupdate.h"
#include "platform/log.h"
#include "platform/paths.h"
#include "vfs/extract.h"
}

#ifdef SDL_PLATFORM_ANDROID
#define NW_WIZARD_ANDROID true
#define NW_WIZARD_FORMATS ".iso or .bin"
#else
#define NW_WIZARD_ANDROID false
#define NW_WIZARD_FORMATS ".iso, or .bin with its .cue"
#endif
#define NW_WIZARD_RESCAN_MS 1000
#define NW_WIZARD_MARGIN 16.0f /* around the window, unscaled */
#define NW_WIZARD_ISSUES_URL "https://github.com/denzi-gh/crashwoc-nuworld/issues/new/choose"
#define NW_WIZARD_DISCORD_URL "https://discord.gg/kmCPpW4KvJ"

typedef enum NwWizardPage {
    NW_PAGE_TRUST,
    NW_PAGE_PICK,
    NW_PAGE_RUN,
    NW_PAGE_DONE,
    NW_PAGE_FAILED,
    NW_PAGE_WELCOME,
} NwWizardPage;

struct NwWizard {
    SDL_Window *window;
    char *root;
    char *import_dir;
    Uint32 dialog_event; /* file dialog results, pushed from the dialog's thread */
    NwWizardPage page;
    NwImport *job;
    const NwManifest *imported;
    char *image;
    bool had_disc;
    NwImageList list;
    Uint64 scanned;  /* SDL_GetTicks of the last scan, 0 = never */
    char notice[512];
    char error[NW_IMPORT_ERROR];
};

static const SDL_DialogFileFilter nw_wizard_filters[] = {
    { "Disc images (.iso, .cue, .bin)", "iso;cue;bin" },
    { "All files", "*" },
};

static const ImVec4 nw_wizard_ok(0.55f, 0.85f, 0.45f, 1.0f);
static const ImVec4 nw_wizard_warn(1.0f, 0.82f, 0.25f, 1.0f);
static const ImVec4 nw_wizard_bad(1.0f, 0.45f, 0.40f, 1.0f);

static const char *nw_wizard_basename(const char *path)
{
    const char *name = path;
    if (SDL_strncmp(path, "content://", 10) == 0) {
        return "Disc image";
    }
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') {
            name = p + 1;
        }
    }
    return name;
}

static void nw_wizard_start(NwWizard *w, const char *image)
{
    char *copy = SDL_strdup(image);
    SDL_free(w->image);
    w->image = copy;
    w->notice[0] = '\0';
    w->job = copy ? nw_import_start(copy, w->root, nw_disc_manifests) : NULL;
    if (w->job) {
        w->page = NW_PAGE_RUN;
    } else {
        SDL_strlcpy(w->error, SDL_GetError(), sizeof(w->error));
        w->page = NW_PAGE_FAILED;
    }
}

/* Runs on the dialog's thread. */
static void SDLCALL nw_wizard_picked(void *user, const char *const *files, int filter)
{
    SDL_Event e;
    (void)filter;
    SDL_zero(e);
    e.type = (Uint32)(uintptr_t)user;
    e.user.data1 = files && files[0] ? SDL_strdup(files[0]) : NULL;
    e.user.data2 = files ? NULL : SDL_strdup(SDL_GetError());
    if (!SDL_PushEvent(&e)) {
        SDL_free(e.user.data1);
        SDL_free(e.user.data2);
    }
}

static void nw_wizard_open_folder(const char *dir)
{
    size_t n = SDL_strlen(dir);
    char *url = (char *)SDL_malloc(n * 3 + 9), *out = url;
    if (!url) {
        return;
    }
    out += SDL_snprintf(out, 9, "file://%s", dir[0] == '/' ? "" : "/");
    for (const unsigned char *p = (const unsigned char *)dir; *p; p++) {
        if (*p == '\\') {
            *out++ = '/';
        } else if (SDL_isalnum(*p) || SDL_strchr("/:-_.~", *p)) {
            *out++ = (char)*p;
        } else {
            out += SDL_snprintf(out, 4, "%%%02X", *p);
        }
    }
    *out = '\0';
    if (!SDL_OpenURL(url)) {
        nw_log_warn(NW_LOG_APP, "cannot open %s: %s", url, SDL_GetError());
    }
    SDL_free(url);
}

NwWizard *nw_wizard_create(SDL_Window *window, const char *root)
{
    NwWizard *w = (NwWizard *)SDL_calloc(1, sizeof(*w));
    if (!w) {
        return NULL;
    }
    w->window = window;
    w->root = SDL_strdup(root);
    w->import_dir = nw_paths_dir(root, NW_PATHS_IMPORT, false);
    w->dialog_event = SDL_RegisterEvents(1);
    w->had_disc = nw_extract_has_disc(root);
    if (!w->root || !w->import_dir) {
        nw_wizard_destroy(w);
        return NULL;
    }
    return w;
}

void nw_wizard_destroy(NwWizard *w)
{
    if (!w) {
        return;
    }
    nw_import_free(w->job);
    nw_import_list_free(&w->list);
    SDL_free(w->image);
    SDL_free(w->import_dir);
    SDL_free(w->root);
    SDL_free(w);
}

void nw_wizard_event(NwWizard *w, const SDL_Event *e)
{
    if (e->type == SDL_EVENT_DROP_FILE && e->drop.data) {
        if (w->page != NW_PAGE_RUN) {
            nw_wizard_start(w, e->drop.data);
        }
    } else if (w->dialog_event && e->type == w->dialog_event) {
        char *path = (char *)e->user.data1, *why = (char *)e->user.data2;
        if (path && w->page == NW_PAGE_PICK) {
            nw_wizard_start(w, path);
        } else if (why) {
            SDL_snprintf(w->notice, sizeof(w->notice), "No file dialog available (%s).%s", why,
                         NW_WIZARD_ANDROID ? "" : " Drop the image here or use the import folder.");
        }
        SDL_free(path);
        SDL_free(why);
    }
}

static void nw_wizard_heading(const char *text)
{
    nw_ui_push_font(NW_UI_BOLD, 1.1f);
    ImGui::SeparatorText(text);
    nw_ui_pop_font();
}

static void nw_wizard_title(const char *text)
{
    nw_ui_push_font(NW_UI_BOLD, 1.35f);
    ImGui::TextUnformatted(text);
    nw_ui_pop_font();
}

static void nw_wizard_wrapped(const ImVec4 &color, const char *text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

static void nw_wizard_align_right(const char *const *labels, int count)
{
    const ImGuiStyle &style = ImGui::GetStyle();
    float width = 0.0f;
    for (int i = 0; i < count; i++) {
        width += ImGui::CalcTextSize(labels[i]).x + style.FramePadding.x * 2.0f + (i ? style.ItemSpacing.x : 0.0f);
    }
    float avail = ImGui::GetContentRegionAvail().x;
    if (avail > width) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - width);
    }
}

static void nw_wizard_folder(NwWizard *w)
{
    Uint64 now = SDL_GetTicks();
    if (!w->scanned || now - w->scanned >= NW_WIZARD_RESCAN_MS) {
        nw_import_list_free(&w->list);
        if (!nw_import_scan(w->import_dir, &w->list)) {
            nw_log_warn(NW_LOG_APP, "cannot list %s: %s", w->import_dir, SDL_GetError());
        }
        w->scanned = now ? now : 1;
    }

    nw_wizard_heading("Import folder");
    ImGui::TextWrapped("Or copy it into this folder and pick it below (Steam Deck: use Desktop Mode).");
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    ImGui::TextWrapped("%s", w->import_dir);
    ImGui::PopStyleColor();
    if (ImGui::Button("Open folder")) {
        nw_wizard_open_folder(w->import_dir);
    }

    const ImGuiTableFlags table = ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX;
    if (ImGui::BeginTable("images", 2, table)) {
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("action", ImGuiTableColumnFlags_WidthFixed);
        for (size_t i = 0; i < w->list.count; i++) {
            ImGui::PushID((int)i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextWrapped("%s", w->list.names[i]);
            ImGui::TableNextColumn();
            if (ImGui::Button("Import")) {
                char *path = NULL;
                if (SDL_asprintf(&path, "%s%s", w->import_dir, w->list.names[i]) >= 0) {
                    nw_wizard_start(w, path);
                    SDL_free(path);
                }
            }
            ImGui::PopID();
        }
        if (!w->list.count) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("No disc images found.");
        }
        ImGui::EndTable();
    }
}

static void nw_wizard_trust(NwWizard *w)
{
    nw_wizard_title("Allow updates");
    ImGui::TextWrapped("Trust NuWorld as a source in Android's settings, so it can install its updates.");
    ImGui::Spacing();
    static const char *const buttons[] = { "Open settings", "Not now" };
    nw_wizard_align_right(buttons, 2);
    const bool opened = !ImGui::Button("Open settings") || nw_android_update_trust();
    ImGui::SameLine();
    if (ImGui::Button("Not now") || !opened) {
        w->page = NW_PAGE_PICK;
    }
}

static NwWizardResult nw_wizard_pick(NwWizard *w)
{
    NwWizardResult result = NW_WIZARD_OPEN;
    nw_wizard_title("Welcome");
    ImGui::TextWrapped("NuWorld needs a disc image of your own copy of the game:");
    ImGui::Bullet();
    ImGui::TextWrapped("Crash Bandicoot: The Wrath of Cortex for PS2: PAL v1.03 or v2.01 Platinum (SLES-50386), USA "
                       "v1.00 or v1.01 Greatest Hits (SLUS-20238)");
    ImGui::BulletText(NW_WIZARD_FORMATS);

    if (w->had_disc) {
        nw_wizard_wrapped(nw_wizard_ok, "A disc is already imported. It is only replaced if the new import works.");
    }
    if (w->notice[0]) {
        nw_wizard_wrapped(nw_wizard_warn, w->notice);
    }

    nw_wizard_heading("Disc image");
    ImGui::BeginDisabled(!w->dialog_event);
    if (ImGui::Button("Choose file...")) {
        SDL_ShowOpenFileDialog(nw_wizard_picked, (void *)(uintptr_t)w->dialog_event, w->window, nw_wizard_filters,
                               (int)SDL_arraysize(nw_wizard_filters), NULL, false);
    }
    ImGui::EndDisabled();
    if (!NW_WIZARD_ANDROID) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("or drop it here");

        nw_wizard_folder(w);
    }

    ImGui::Spacing();
    ImGui::Separator();
    if (!NW_WIZARD_ANDROID) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        ImGui::TextWrapped("Data folder: %s", w->root);
        ImGui::PopStyleColor();
    }
    static const char *const both[] = { "Start game", "Quit" }, *const quit[] = { "Quit" };
    nw_wizard_align_right(w->had_disc ? both : quit, w->had_disc ? 2 : 1);
    if (w->had_disc) {
        if (ImGui::Button("Start game")) {
            result = NW_WIZARD_CLOSED;
        }
        ImGui::SameLine();
    }
    if (ImGui::Button("Quit")) {
        result = NW_WIZARD_QUIT;
    }
    return result;
}

static void nw_wizard_run(NwWizard *w)
{
    uint64_t done, total;
    NwImportState state = nw_import_poll(w->job, &done, &total);
    if (state != NW_IMPORT_RUNNING) {
        if (state == NW_IMPORT_FAILED) {
            SDL_strlcpy(w->error, nw_import_error(w->job), sizeof(w->error));
        }
        w->imported = state == NW_IMPORT_DONE ? nw_import_manifest(w->job) : NULL;
        nw_import_free(w->job);
        w->job = NULL;
        w->page = state == NW_IMPORT_DONE ? NW_PAGE_DONE : state == NW_IMPORT_FAILED ? NW_PAGE_FAILED : NW_PAGE_PICK;
        if (state == NW_IMPORT_CANCELLED) {
            SDL_strlcpy(w->notice, "Import cancelled. Nothing was changed.", sizeof(w->notice));
        }
        return;
    }

    nw_wizard_title("Importing");
    ImGui::TextWrapped("%s", nw_wizard_basename(w->image));
    ImGui::Spacing();
    if (!total) {
        ImGui::TextUnformatted("Checking the disc...");
        ImGui::ProgressBar(-1.0f * (float)ImGui::GetTime(), ImVec2(-FLT_MIN, 0.0f), "");
    } else {
        char overlay[32];
        float fraction = (float)((double)done / (double)total);
        SDL_snprintf(overlay, sizeof(overlay), "%d%%", (int)(done * 100 / total));
        ImGui::TextUnformatted("Copying and checking files...");
        ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 0.0f), overlay);
        ImGui::TextDisabled("%llu of %llu MB", (unsigned long long)(done >> 20), (unsigned long long)(total >> 20));
    }
    ImGui::Spacing();
    static const char *const cancel[] = { "Cancel" };
    nw_wizard_align_right(cancel, 1);
    if (ImGui::Button("Cancel")) {
        nw_import_cancel(w->job);
    }
}

static NwWizardResult nw_wizard_done(NwWizard *w)
{
    char matches[64];
    SDL_snprintf(matches, sizeof(matches), "Every file matches %s", w->imported ? w->imported->name : "the disc");
    nw_wizard_title("Disc imported");
    nw_wizard_wrapped(nw_wizard_ok, matches);
    if (NW_WIZARD_ANDROID) {
        ImGui::TextWrapped("You will not need the disc image again, you can delete it if you want!");
    } else {
        ImGui::TextWrapped("The game files are in %s" NW_DISC_DIR ". You will not need the disc image again, you can delete it if you want!",
                           w->root);
    }
    ImGui::Spacing();
    static const char *const next[] = { NW_WIZARD_ANDROID ? "Start game" : "Continue" };
    nw_wizard_align_right(next, 1);
    if (ImGui::Button(next[0])) {
        if (NW_WIZARD_ANDROID) {
            return NW_WIZARD_CLOSED;
        }
        w->page = NW_PAGE_WELCOME;
    }
    return NW_WIZARD_OPEN;
}

static NwWizardResult nw_wizard_welcome(void)
{
    nw_wizard_title("Welcome to NuWorld");

    nw_wizard_heading("Settings");
    ImGui::Bullet();
    ImGui::TextWrapped("Video, audio, controls and gameplay are in the pause menu under Options.");
    ImGui::Bullet();
    ImGui::TextWrapped("F1 opens N. Hanced Movement, saves and help.");

    nw_wizard_heading("Support");
    ImGui::TextWrapped("Report bugs on GitHub. Updates are posted on Discord.");
    if (ImGui::Button("Report a bug")) {
        SDL_OpenURL(NW_WIZARD_ISSUES_URL);
    }
    ImGui::SameLine();
    if (ImGui::Button("Discord")) {
        SDL_OpenURL(NW_WIZARD_DISCORD_URL);
    }

    ImGui::Spacing();
    static const char *const start[] = { "Start game" };
    nw_wizard_align_right(start, 1);
    return ImGui::Button("Start game") ? NW_WIZARD_CLOSED : NW_WIZARD_OPEN;
}

static void nw_wizard_failed(NwWizard *w)
{
    nw_wizard_title("Import failed");
    ImGui::TextWrapped("%s", nw_wizard_basename(w->image ? w->image : ""));
    nw_wizard_wrapped(nw_wizard_bad, w->error);
    ImGui::TextWrapped("NuWorld runs PAL v1.03 and v2.01 (SLES-50386) and USA v1.00 and v1.01 (SLUS-20238). The data "
                       "folder is unchanged.");
    ImGui::Spacing();
    static const char *const buttons[] = { "Try again", "Back" };
    nw_wizard_align_right(buttons, 2);
    if (ImGui::Button("Try again") && w->image) {
        nw_wizard_start(w, w->image); /* copies the path before freeing the old one */
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Back")) {
        w->page = NW_PAGE_PICK;
    }
}

NwWizardResult nw_wizard_draw(NwWizard *w)
{
    NwWizardResult result = NW_WIZARD_OPEN;
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    float scale = ImGui::GetStyle().FontScaleDpi;
    float margin = NW_WIZARD_MARGIN * scale;
    float width = SDL_max(SDL_min(vp->WorkSize.x - 2.0f * margin, 760.0f * scale), 240.0f);
    float height = SDL_max(vp->WorkSize.y - 2.0f * margin, 120.0f);

    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, height));
    ImGui::Begin(NW_APP_NAME, NULL,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextDisabled(NW_APP_NAME " - first-time setup");
    if (w->page == NW_PAGE_TRUST && nw_android_update_trusted()) {
        w->page = NW_PAGE_PICK;
    }
    switch (w->page) {
    case NW_PAGE_TRUST:
        nw_wizard_trust(w);
        break;
    case NW_PAGE_PICK:
        result = nw_wizard_pick(w);
        break;
    case NW_PAGE_RUN:
        nw_wizard_run(w);
        break;
    case NW_PAGE_DONE:
        result = nw_wizard_done(w);
        break;
    case NW_PAGE_FAILED:
        nw_wizard_failed(w);
        break;
    case NW_PAGE_WELCOME:
        result = nw_wizard_welcome();
        break;
    }
    ImGui::End();
    return result;
}
