// rcr_gallery.cpp - the achievements page, opened from the in-game menu.
#include "rcr_ach.h"
#include "rcr_track.h"
#if __has_include(<imgui.h>) || __has_include("imgui.h")
#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "cyc_pads.h"
#include <cstdio>

static bool s_open, s_just;
static int  s_ask;
extern "C" void rcr_gallery_open(void) { s_open = s_just = true; s_ask = 0; }
extern "C" bool rcr_gallery_is_open(void) { return s_open; }

/* Controllers come through the same SDL3 reader as the game (cyc_pads.h) and
 * act as arrow keys here, so every pad that plays can also turn these pages. */
static void pads(ImGuiIO &io)
{
    static uint32_t was;
    static int held;
    const CycPad *pad;
    uint32_t now = 0;
    const int n = cyc_pads_read(&pad);
    for (int i = 0; i < n; ++i) {
        const uint32_t b = pad[i].buttons;
        if ((b >> 11 & 1) || pad[i].axes[1] < -16000) now |= 1;      /* up, down, left, right, A, B */
        if ((b >> 12 & 1) || pad[i].axes[1] > 16000) now |= 2;
        if ((b >> 13 & 1) || pad[i].axes[0] < -16000) now |= 4;
        if ((b >> 14 & 1) || pad[i].axes[0] > 16000) now |= 8;
        if (b & 1) now |= 16;
        if (b & 2) now |= 32;
    }
    if (s_just) was = now;                                 /* the press that opened the page is not one here */
    held = now && now == was ? held + 1 : 0;
    const uint32_t fire = (now & ~was) | (held > 24 && held % 5 == 0 ? now & 15 : 0);
    static const ImGuiKey KEY[6] = { ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Space, ImGuiKey_Escape };
    for (int i = 0; i < 6; ++i) if (fire >> i & 1) { io.AddKeyEvent(KEY[i], true); io.AddKeyEvent(KEY[i], false); }
    was = now;
}

static void badge(ImDrawList *d, ImVec2 at, float size, int id, bool lit)
{
    uint32_t p[256];
    rcr_ach_badge(id, lit, p);
    const float u = size / 16.0f;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16;) {
            const uint32_t c = p[y * 16 + x];
            int n = 1;
            while (x + n < 16 && p[y * 16 + x + n] == c) ++n;
            if (c) d->AddRectFilled(ImVec2(at.x + x * u, at.y + y * u), ImVec2(at.x + (x + n) * u, at.y + (y + 1) * u),
                                    IM_COL32(c >> 16 & 255, c >> 8 & 255, c & 255, 255));
            x += n;
        }
}

extern "C" void rcr_gallery_render(void)
{
    if (!s_open) return;
    ImGuiIO &io = ImGui::GetIO();
    if (s_just) ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_Manual, nullptr, 0);
    pads(io);
    const float s = io.DisplaySize.y / 720.0f > 0.6f ? io.DisplaySize.y / 720.0f : 0.6f;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(14, 16, 28, 245));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28 * s, 20 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##achievements", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar(2);
    if (s_just) ImGui::SetWindowFocus();
    const float base = ImGui::GetFontSize();
    int points = 0, all = 0;
    const int have = rcr_ach_total(&points);
    for (int i = 1; i <= ACHIEVEMENTS; ++i) all += rcr_ach_info(i)->points;
    ImGui::SetWindowFontScale(30 * s / base);
    ImGui::TextUnformatted("Achievements");
    ImGui::SetWindowFontScale(18 * s / base);
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 28 * s - ImGui::CalcTextSize("Close  (Esc / B)").x - 24 * s);
    const bool close = ImGui::Button("Close  (Esc / B)");
    ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.30f, 1), "%d of %d unlocked     %d of %d points", have, ACHIEVEMENTS, points, all);
    if (rcr_ach_blocked()) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "A cheat is on, so nothing counts right now.");
    ImGui::ProgressBar(have / (float)ACHIEVEMENTS, ImVec2(-1, 8 * s), "");
    ImGui::Spacing();
    ImGui::BeginChild("list", ImVec2(0, -34 * s), false, ImGuiWindowFlags_NavFlattened);
    ImGui::SetWindowFontScale(17 * s / base);
    const int columns = io.DisplaySize.x / s > 1000 ? 2 : 1;
    const float gap = 10 * s, w = (ImGui::GetContentRegionAvail().x - gap * (columns - 1)) / columns, h = 76 * s, pad = 8 * s;
    int n = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (int id = 1; id <= ACHIEVEMENTS; ++id) {
            const bool lit = rcr_ach_have(id);
            if (lit == (pass != 0)) continue;              // what you have comes first
            const RcrAchievement *a = rcr_ach_info(id);
            if (n % columns) ImGui::SameLine(0, gap);
            ++n;
            ImGui::PushID(id);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::PushStyleColor(ImGuiCol_Header, 0u);
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, 0u);
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, 0u);
            ImGui::PushStyleColor(ImGuiCol_NavHighlight, IM_COL32(255, 205, 80, 255));
            ImGui::Selectable("##row", false, 0, ImVec2(w, h));
            ImGui::PopStyleColor(4);
            if (s_just && n == 1) { ImGui::SetItemDefaultFocus(); ImGui::SetKeyboardFocusHere(-1); }
            const bool hot = ImGui::IsItemFocused() || ImGui::IsItemHovered();
            if (ImGui::IsItemVisible()) {
                ImDrawList *d = ImGui::GetWindowDrawList();
                d->AddRectFilled(at, ImVec2(at.x + w, at.y + h), hot ? IM_COL32(52, 60, 96, 255) : lit ? IM_COL32(32, 37, 62, 255) : IM_COL32(24, 26, 38, 255), 6 * s);
                badge(d, ImVec2(at.x + pad, at.y + pad), h - 2 * pad, id, lit);
                const float tx = at.x + h + pad * 0.5f, right = at.x + w - pad;
                ImFont *f = ImGui::GetFont();
                char num[64];
                snprintf(num, sizeof num, "%u", a->points);
                const ImVec2 ns = f->CalcTextSizeA(20 * s, 1e6f, 0, num);
                d->AddText(f, 20 * s, ImVec2(right - ns.x, at.y + pad), lit ? IM_COL32(255, 205, 80, 255) : IM_COL32(110, 116, 132, 255), num);
                d->AddText(f, 20 * s, ImVec2(tx, at.y + pad - 1 * s), lit ? IM_COL32(255, 255, 255, 255) : IM_COL32(170, 176, 192, 255), a->title);
                d->AddText(f, 15.5f * s, ImVec2(tx, at.y + pad + 22 * s), lit ? IM_COL32(190, 198, 222, 255) : IM_COL32(128, 134, 152, 255), a->task, nullptr, right - tx - 4 * s);
                num[0] = 0;
                if (lit) snprintf(num, sizeof num, "%s", rcr_ach_date(id));
                else if (a->counter >= 0) snprintf(num, sizeof num, "%u / %u", rcr_ach_progress(id), a->goal);
                const ImVec2 ds = f->CalcTextSizeA(13 * s, 1e6f, 0, num);
                d->AddText(f, 13 * s, ImVec2(right - ds.x, at.y + h - pad - ds.y + 2 * s), IM_COL32(140, 148, 172, 255), num);
            }
            ImGui::PopID();
        }
    ImGui::EndChild();
    ImGui::SetWindowFontScale(14 * s / base);
    if (ImGui::SmallButton(s_ask ? "Really forget all achievements? Press again" : "Start over...")) {
        if (s_ask) rcr_ach_reset_all();
        s_ask = !s_ask;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Kept on this computer only, in achievements.txt.");
    const bool back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) ||
                      ImGui::IsKeyPressed(ImGuiKey_Backspace, false);
    ImGui::End();
    ImGui::PopStyleColor(2);
    if (close || (back && !s_just)) { s_open = false; ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_AutoFirst); }
    s_just = false;
}
#else
extern "C" void rcr_gallery_open(void) {}
extern "C" bool rcr_gallery_is_open(void) { return false; }
extern "C" void rcr_gallery_render(void) {}
#endif
