-- Run from the repository root:
--   xmake lua apps/desktop/tests/true_portable_scope_test.lua true   (portable)
--   xmake lua apps/desktop/tests/true_portable_scope_test.lua false  (installer)
-- A path that no longer matches after an upstream merge only warns in Xmake,
-- and the build would quietly go back to Credential Manager. Fail here instead.
function main(portable)
    import("core.project.config")
    import("core.project.project")
    config.load()
    config.set("plat", "windows", {force = true})
    config.set("arch", "x64", {force = true})
    portable = portable == "true"
    config.set("CROSSDESK_PORTABLE", portable, {force = true})
    local targets = project.targets()
    local function check(name, file, expected)
        local found = false
        for _, source in ipairs(targets[name]:sourcefiles()) do
            if path.filename(source) == file then found = true end
        end
        assert(found == expected, "%s: %s must %sbe compiled", name, file, expected and "" or "not ")
    end
    check("private_file", "private_file.cpp", not portable)
    for _, file in ipairs({"private_file_portable.cpp", "protected_files.cpp", "sealed.cpp"}) do
        check("private_file", file, portable)
    end
    check("desktop_credentials", "credential_store.cpp", not portable)
    for _, file in ipairs({"credential_store_portable.cpp", "vault.cpp", "master_password_dialog.cpp",
        "path_check.cpp", "protection.cpp", "protection_ui.cpp", "update_setting.cpp"}) do
        check("desktop_credentials", file, portable)
    end
    -- Without it save_prompt.h, protection_ui.h and cache_file.h supply empty
    -- functions, and the device's own files would silently stay unprotected.
    for _, name in ipairs({"desktop_credentials", "gui"}) do
        assert(table.contains(table.wrap(targets[name]:get("defines")), "CROSSDESK_PORTABLE=1") == portable,
            "%s: wrong save prompt variant", name)
    end
    -- These two upstream files carry the hooks. They must stay in that target.
    check("gui", "win_tray.cpp", true)
    check("gui", "settings_manager.cpp", true)
    check("crossdesk", "temporary_service.cpp", portable)
    assert(table.contains(table.wrap(targets.crossdesk:get("defines")), "CROSSDESK_PORTABLE=1") == portable,
        "crossdesk: main.cpp must %sstart the temporary service", portable and "" or "not ")
    -- No other target may bring the replaced sources back.
    local display = false
    for name, target in pairs(targets) do
        for _, source in ipairs(target:sourcefiles()) do
            local file = path.filename(source)
            assert(not portable or (file ~= "credential_store.cpp" and file ~= "private_file.cpp") or
                source:find("minirtc", 1, true), "%s still compiles %s", name, source)
            -- Every user of the display record must agree on where it is stored.
            if file == "vdd_display.cpp" then
                display = true
                assert(table.contains(table.wrap(target:get("defines")), "CROSSDESK_PORTABLE=1") == portable,
                    "%s: wrong storage for the display mode", name)
            end
        end
    end
    assert(display, "vdd_display.cpp moved: check where the display mode is stored")
    print("True portable scopes passed: portable=%s", portable)
end
