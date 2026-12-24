// Memory and Drivers pages.
#include <algorithm>

#include "../core/text.h"
#include "app.h"

namespace dilim {

void App::memory(RectF r) {
    float y = pageTitle(r, S::NavMemory);
    const MemoryStatus& m = session.memory;
    if (!m.total || session.apps.empty()) return empty(r, tr(S::Analyzing));

    const MemoryState state = judge(m);
    const Color tone = state == MemoryState::Tight ? ui.theme->critical : state == MemoryState::Busy ? ui.theme->serious : ui.theme->accent;
    const RectF top{r.x, y, r.w, 178};
    ui.card(top);
    g.text(trf(S::MemoryUsed, {formatSize(m.used()), formatSize(m.total)}), {top.x + 18, top.y + 12, top.w - 260, 30}, Font::Title, ui.theme->text);
    ui.bar({top.x + 18, top.y + 50, top.w - 36, 10}, m.load(), tone);
    const float half = (top.w - 36) / 2;
    g.text(trf(S::MemoryAvailable, {formatSize(m.available)}), {top.x + 18, top.y + 66, half, 20}, Font::Small, ui.theme->dim);
    g.text(trf(S::MemoryCommit, {formatSize(m.committed), formatSize(m.commitLimit)}), {top.x + 18 + half, top.y + 66, half, 20}, Font::Small, ui.theme->dim, Align::Right);
    g.icon(state == MemoryState::Fine ? icon::Check : icon::Warning, {top.x + 16, top.y + 92, 20, 22}, state == MemoryState::Fine ? ui.theme->good : tone);
    g.text(tr(state == MemoryState::Fine ? S::MemoryFine : state == MemoryState::Busy ? S::MemoryBusy : S::MemoryTight), {top.x + 44, top.y + 92, top.w - 62, 22}, Font::Body, ui.theme->text);

    const auto label = tr(session.freeing ? S::FreeingMemory : S::FreeMemory);
    const float w = ui.buttonWidth(label);
    if (ui.button(idOf("freemem"), {top.x + 18, top.y + 128, w, 34}, label, ButtonKind::Normal, 0, !session.freeing)) session.freeMemoryNow();
    std::wstring note = tr(S::FreeMemoryHint);
    if (session.freed) {
        const auto& f = *session.freed;
        note = f.after > f.before + (50ull << 20) ? trf(S::FreeMemoryResult, {formatSize(f.after - f.before), formatSize(f.before), formatSize(f.after)}) : std::wstring(tr(S::FreeMemoryNothing));
    } else if (session.closeNote) {
        note = session.closeNote.str();
    }
    g.paragraph(note, top.x + 18 + w + 16, top.y + 127, top.w - w - 52, Font::Small, session.freed || session.closeNote ? ui.theme->text : ui.theme->dim);
    y += top.h + 14;

    const RectF c{r.x, y, r.w, r.h - y - 20};
    ui.card(c);
    const auto& apps = session.apps;
    const double biggest = std::max(1.0, double(apps.front().bytes));
    const float cw = ui.buttonWidth(tr(S::CloseProgram));
    table(
        idOf("apps"), inset(c, 2, 2), {{S::ColProgram, 1}, {S::ColProcesses, 90, Align::Right}, {S::Count, 170}, {S::ColMemory, 100, Align::Right}, {S::Count, cw + 24}}, apps.size(), memoryScroll_,
        [&](size_t i, int column, RectF cell) {
            const AppMemory& a = apps[i];
            switch (column) {
            case 0: {
                g.text(a.name, cell, Font::Body, a.windows ? ui.theme->dim : ui.theme->text);
                const float used = g.measure(a.name, Font::Body) + 10;
                if (a.windows && used < cell.w - 60) g.text(tr(S::PartOfWindows), {cell.x + used, cell.y, cell.w - used, cell.h}, Font::Small, ui.theme->dim);
                break;
            }
            case 1: g.text(formatCount(a.pids.size()), cell, Font::Small, ui.theme->dim, Align::Right); break;
            case 2: ui.bar({cell.x, cell.y + 12, cell.w, 6}, double(a.bytes) / biggest, a.windows ? ui.theme->dim.with(0.5f) : ui.theme->accent); break;
            case 3: g.text(formatSize(a.bytes), cell, Font::Body, ui.theme->text, Align::Right); break;
            case 4:
                if (a.closable && ui.button(idOf("closeapp", i), {cell.x, cell.y + 2, cw, cell.h - 4}, tr(S::CloseProgram))) session.pendingClose = a;
                break;
            }
        },
        [&](size_t i) {
            const std::wstring path = apps[i].path;
            openMenu({ui.in.x, ui.in.y, 0, 0}, {{tr(S::MenuOpen), [this, path] { host.reveal(path); }, !path.empty()}, {tr(S::MenuCopyPath), [this, path] { host.copy(path); }, !path.empty()}});
        });
}

void App::closeDialog() {
    const AppMemory& a = *session.pendingClose;
    const RectF r = dialogFrame(500, 200);
    g.text(trf(S::CloseTitle, {a.name}), {r.x, r.y, r.w, 30}, Font::Title, ui.theme->text);
    g.paragraph(tr(S::CloseBody), r.x, r.y + 42, r.w, Font::Body, ui.theme->text);
    const float bottom = r.y + r.h, w = ui.buttonWidth(tr(S::CloseProgram)), cw = ui.buttonWidth(tr(S::Cancel));
    if (ui.button(idOf("doclose"), {r.x + r.w - w, bottom - 36, w, 36}, tr(S::CloseProgram), ButtonKind::Primary)) return session.confirmClose();
    if (ui.button(idOf("no"), {r.x + r.w - w - cw - 10, bottom - 36, cw, 36}, tr(S::Cancel)) || ui.in.key == VK_ESCAPE) session.pendingClose.reset();
}

void App::drivers(RectF r) {
    float y = pageTitle(r, S::NavDrivers);
    if (!session.driversLoaded) return empty(r, tr(S::DriversLoading));
    const auto open = [this](const wchar_t* link) {
        if (host.open) ui.defer([this, link = std::wstring(link)] { host.open(link); });
    };
    const size_t problems = size_t(std::count_if(session.drivers.begin(), session.drivers.end(), [](const auto& d) { return d.broken(); }));

    const auto& result = session.updateResult;
    const size_t listed = result && SUCCEEDED(result->error) ? std::min<size_t>(result->found.size(), 4) : 0;
    const RectF top{r.x, y, r.w, 132 + float(listed) * 22};
    ui.card(top);
    g.icon(problems ? icon::Warning : icon::Check, {top.x + 16, top.y + 15, 20, 24}, problems ? ui.theme->serious : ui.theme->good);
    g.text(problems ? trf(S::DriversProblems, {formatCount(problems)}) : trf(S::DriversOk, {formatCount(session.drivers.size())}), {top.x + 46, top.y + 12, top.w - 230, 30}, Font::Title, ui.theme->text);
    const float dw = ui.buttonWidth(tr(S::OpenDeviceManager));
    if (ui.button(idOf("devmgmt"), {top.x + top.w - dw - 16, top.y + 14, dw, 32}, tr(S::OpenDeviceManager))) open(L"devmgmt.msc");
    g.paragraph(tr(S::DriversHint), top.x + 18, top.y + 48, top.w - 36, Font::Small, ui.theme->dim);

    const float by = top.y + 86, w = ui.buttonWidth(tr(S::CheckUpdates));
    if (ui.button(idOf("askwu"), {top.x + 18, by, w, 32}, tr(S::CheckUpdates), ButtonKind::Primary, 0, !session.updateSearch)) session.searchDriverUpdates();
    std::wstring answer;
    if (session.updateSearch) answer = tr(S::CheckingUpdates);
    else if (result && FAILED(result->error)) {
        wchar_t code[16];
        swprintf_s(code, L"0x%08lX", static_cast<unsigned long>(result->error));
        answer = trf(S::UpdatesFailed, {code});
    } else if (result) {
        answer = result->found.empty() ? std::wstring(tr(S::UpdatesNone)) : trf(S::UpdatesFound, {formatCount(result->found.size())});
    }
    const float ow = listed ? ui.buttonWidth(tr(S::OpenUpdates)) : 0;
    g.text(answer, {top.x + 34 + w, by, top.w - w - ow - 66, 32}, Font::Body, ui.theme->text);
    if (listed && ui.button(idOf("openwu"), {top.x + top.w - ow - 16, by, ow, 32}, tr(S::OpenUpdates))) open(L"ms-settings:windowsupdate-optionalupdates");
    for (size_t i = 0; i < listed; ++i) {
        const auto& u = result->found[i];
        g.text(u.title + (u.date ? L"  \x00B7  " + formatDate(u.date) : std::wstring()), {top.x + 34 + w, by + 34 + float(i) * 22, top.w - w - 60, 22}, Font::Small, ui.theme->text);
    }
    y += top.h + 10;

    if (ui.checkbox(idOf("msdrivers"), {r.x, y, 22, 26}, microsoftDrivers_)) microsoftDrivers_ = !microsoftDrivers_, driversScroll_ = {};
    g.text(tr(S::ShowMicrosoftDrivers), {r.x + 30, y, r.w - 30, 26}, Font::Body, ui.theme->text);
    y += 34;
    size_t rows = session.drivers.size();  // Windows' own come last
    if (!microsoftDrivers_)
        while (rows && !session.drivers[rows - 1].problem && session.drivers[rows - 1].microsoft()) --rows;
    const RectF c{r.x, y, r.w, r.h - y - 20};
    ui.card(c);
    table(
        idOf("drivers"), inset(c, 2, 2), {{S::ColDevice, 0.62f}, {S::ColProvider, 0.38f}, {S::ColVersion, 140}, {S::ColDriverDate, 100, Align::Right}}, rows, driversScroll_,
        [&](size_t i, int column, RectF cell) {
            const DriverInfo& d = session.drivers[i];
            switch (column) {
            case 0:
                if (d.problem) g.icon(d.broken() ? icon::Warning : icon::Info, {cell.x - 2, cell.y, 18, cell.h}, d.broken() ? ui.theme->serious : ui.theme->dim), cell.x += 22, cell.w -= 22;
                g.text(d.devices > 1 ? d.device + L"  \x00D7" + std::to_wstring(d.devices) : d.device, cell, Font::Body, ui.theme->text);
                break;
            case 1: g.text(d.problem ? explainProblem(d.problem).str() : d.provider, cell, Font::Small, d.broken() ? ui.theme->text : ui.theme->dim); break;
            case 2: g.text(d.version, cell, Font::Small, ui.theme->dim); break;
            case 3: g.text(d.date ? formatDate(d.date) : std::wstring(), cell, Font::Small, ui.theme->dim, Align::Right); break;
            }
        },
        [&](size_t i) {
            const DriverInfo& d = session.drivers[i];
            const std::wstring details = d.device + L"\t" + d.provider + L"\t" + d.version;
            std::vector<MenuItem> m{{tr(S::MenuCopyDetails), [this, details] { host.copy(details); }}};
            if (const wchar_t* page = vendorPage(d)) m.push_back({tr(S::OpenVendorPage), [this, link = std::wstring(page)] { host.open(link); }});
            openMenu({ui.in.x, ui.in.y, 0, 0}, std::move(m));
        });
}

}  // namespace dilim
