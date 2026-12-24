// Pages about the PC itself: disk health, memory, startup programs, drivers.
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

// --- disk health ------------------------------------------------------------------------

static std::wstring usedTime(uint64_t hours) {
    return trf(hours < 48 ? S::HoursN : S::DaysN, {formatCount(hours < 48 ? hours : hours / 24)});
}

void App::health(RectF r) {
    float y = pageTitle(r, S::NavHealth);
    if (!session.healthLoaded) return empty(r, tr(S::HealthLoading));
    const float bw = ui.buttonWidth(tr(S::Refresh), true);
    if (ui.button(idOf("rehealth"), {r.x + r.w - bw, 18, bw, 34}, tr(S::Refresh), ButtonKind::Normal, icon::Refresh, !session.healthLoading)) session.loadHealth();
    y += g.paragraph(tr(S::HealthHint), r.x, y - 8, r.w, Font::Body, ui.theme->dim) + 6;

    struct Fact {
        S name;
        std::wstring value;
    };
    const float columns = std::max(1.f, std::floor((r.w - 36) / 170));
    float content = 0;
    std::vector<std::pair<std::vector<Fact>, float>> cards;
    for (const auto& d : session.health) {
        std::vector<Fact> f;
        if (d.temperature) f.push_back({S::FactTemperature, std::to_wstring(*d.temperature) + L" °C"});
        if (d.lifeUsed) f.push_back({S::FactLife, formatPercent(*d.lifeUsed / 100.0)});
        if (d.hours) f.push_back({S::FactHours, usedTime(*d.hours)});
        if (d.written) f.push_back({S::FactWritten, formatSize(*d.written)});
        if (d.readable) f.push_back(d.nvme ? Fact{S::FactErrors, formatCount(d.dataErrors)} : Fact{S::FactReplaced, formatCount(d.replaced)});
        const float h = 104 + float(judge(d).reasons.size()) * 22 + std::ceil(float(f.size()) / columns) * 56;
        content += h + 14;
        cards.emplace_back(std::move(f), h);
    }
    const RectF body{r.x, y, r.w + 14, r.h - y};
    y -= ui.beginScroll(idOf("health"), body, content + 10, healthScroll_);
    for (size_t i = 0; i < cards.size(); ++i) {
        const DiskHealth& d = session.health[i];
        const auto& [facts, h] = cards[i];
        const HealthVerdict v = judge(d);
        const RectF c{r.x, y, r.w, h};
        ui.card(c);
        g.text(d.model, {c.x + 18, c.y + 12, c.w - 200, 30}, Font::Title, ui.theme->text);
        g.text(d.letters, {c.x + c.w - 178, c.y + 12, 160, 30}, Font::Title, ui.theme->dim, Align::Right);
        g.text(std::wstring(tr(d.rotational ? S::DiskHdd : S::DiskSsd)) + L"  \x00B7  " + formatSize(d.size), {c.x + 18, c.y + 40, c.w - 36, 20}, Font::Small, ui.theme->dim);
        const bool bad = v.condition == Condition::Bad, watch = v.condition == Condition::Watch, good = v.condition == Condition::Good;
        g.icon(good ? icon::Check : v.condition == Condition::Unknown ? icon::Info : icon::Warning, {c.x + 16, c.y + 66, 20, 24}, good ? ui.theme->good : bad ? ui.theme->critical : watch ? ui.theme->serious : ui.theme->dim);
        g.text(tr(good ? S::HealthGood : bad ? S::HealthBad : watch ? S::HealthWatch : S::HealthUnknown), {c.x + 44, c.y + 66, c.w - 60, 24}, Font::Strong, ui.theme->text);
        float ty = c.y + 90;
        for (const auto& reason : v.reasons) {
            g.text(reason.str(), {c.x + 44, ty, c.w - 60, 22}, Font::Body, ui.theme->text);
            ty += 22;
        }
        ty += 6;
        for (size_t f = 0; f < facts.size(); ++f) {
            const float fx = c.x + 18 + float(f % size_t(columns)) * 170, fy = ty + float(f / size_t(columns)) * 56;
            g.text(tr(facts[f].name), {fx, fy, 160, 20}, Font::Small, ui.theme->dim);
            g.text(facts[f].value, {fx, fy + 18, 160, 28}, Font::Title, ui.theme->text);
        }
        y += h + 14;
    }
    ui.endScroll();
}

// --- startup programs -----------------------------------------------------------------------

void App::startup(RectF r) {
    float y = pageTitle(r, S::NavStartup);
    if (!session.startupLoaded) return empty(r, tr(S::StartupLoading));
    const auto& list = session.startup;
    if (list.empty()) return empty(r, tr(S::StartupNone));
    uint64_t bytes = 0;
    size_t off = 0;
    for (size_t i = 0; i < list.size(); ++i) {
        off += !list[i].enabled;
        // Two entries can start the same program; count it once.
        const bool again = std::any_of(list.begin(), list.begin() + ptrdiff_t(i), [&](const auto& e) { return e.enabled && equalsIgnoreCase(e.path, list[i].path); });
        if (list[i].enabled && !again) bytes += session.memoryOf(list[i]);
    }
    const RectF top{r.x, y, r.w, 122};
    ui.card(top);
    g.text(trf(S::StartupSummary, {formatCount(list.size() - off), formatCount(off)}), {top.x + 18, top.y + 12, top.w - 220, 30}, Font::Title, ui.theme->text);
    const float sw = ui.buttonWidth(tr(S::StartupOpenSettings));
    if (ui.button(idOf("startupsettings"), {top.x + top.w - sw - 16, top.y + 14, sw, 32}, tr(S::StartupOpenSettings)) && host.open) ui.defer([this] { host.open(L"ms-settings:startupapps"); });
    if (bytes) g.text(trf(S::StartupMemory, {formatSize(bytes)}), {top.x + 18, top.y + 44, top.w - 36, 24}, Font::Body, ui.theme->text);
    g.paragraph(tr(S::StartupHint), top.x + 18, top.y + 74, top.w - 36, Font::Small, ui.theme->dim);
    y += top.h + 14;

    const RectF c{r.x, y, r.w, r.h - y - 20};
    ui.card(c);
    const float bw = std::max(ui.buttonWidth(tr(S::TurnOff)), ui.buttonWidth(tr(S::TurnOn)));
    table(
        idOf("startup"), inset(c, 2, 2), {{S::ColProgram, 0.55f}, {S::ColPublisher, 0.45f}, {S::ColMemory, 90, Align::Right}, {S::ColState, 90, Align::Center}, {S::Count, bw + 24}}, list.size(), startupScroll_,
        [&](size_t i, int column, RectF cell) {
            const StartupEntry& e = list[i];
            const Color ink = e.enabled ? ui.theme->text : ui.theme->dim;
            switch (column) {
            case 0: {
                g.text(e.name, cell, Font::Body, ink);
                const float used = g.measure(e.name, Font::Body) + 10;
                if (e.missing && used < cell.w - 60) g.text(tr(S::StartupMissing), {cell.x + used, cell.y, cell.w - used, cell.h}, Font::Small, ui.theme->dim);
                break;
            }
            case 1: g.text(e.publisher, cell, Font::Small, ui.theme->dim); break;
            case 2:
                if (const uint64_t b = session.memoryOf(e)) g.text(formatSize(b), cell, Font::Body, ink, Align::Right);
                break;
            case 3: g.text(tr(e.enabled ? S::StateOn : S::StateOff), cell, Font::Body, ink, Align::Center); break;
            case 4: {
                const bool admin = e.forAll() && !session.elevated && !session.demo;
                const RectF b{cell.x, cell.y + 2, bw, cell.h - 4};
                if (ui.button(idOf("toggle", i), b, tr(e.enabled ? S::TurnOff : S::TurnOn), ButtonKind::Normal, 0, !admin && !e.locked)) session.toggleStartup(i);
                if ((admin || e.locked) && ui.hover(b)) ui.tooltip(tr(e.locked ? S::StartupPolicy : S::StartupNeedsAdmin));
                break;
            }
            }
        },
        [&](size_t i) {
            const std::wstring path = list[i].path, command = list[i].command;
            openMenu({ui.in.x, ui.in.y, 0, 0}, {{tr(S::MenuOpen), [this, path] { host.reveal(path); }, !path.empty() && !list[i].missing}, {tr(S::MenuCopyDetails), [this, command] { host.copy(command); }, !command.empty()}});
        });
}

}  // namespace dilim
