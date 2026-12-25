-- Everything the portable Windows build changes compared with upstream.
-- Reopening a target adds to its existing definition, so targets.lua stays
-- untouched and upstream merges cannot conflict with these settings.
--
-- Called from the root xmake.lua: paths are relative to the calling script.
-- Verify with: xmake lua apps/desktop/tests/true_portable_scope_test.lua true
function setup_true_portable()
    if is_plat("windows") and is_config("CROSSDESK_PORTABLE", true) then
        -- Keep key files usable after the folder moves to another computer.
        target("private_file")
            remove_files("apps/desktop/src/common/private_file.cpp")
            add_files("apps/desktop/src/portable/private_file_portable.cpp",
                "apps/desktop/src/portable/protected_files.cpp",
                "apps/desktop/src/portable/sealed.cpp")
            add_includedirs("apps/desktop/src")
        target_end()

        -- Keep saved passwords in data\vault.json, not in Credential Manager.
        target("desktop_credentials")
            remove_files("apps/desktop/src/common/credential_store.cpp")
            add_files("apps/desktop/src/portable/credential_store_portable.cpp",
                "apps/desktop/src/portable/protection.cpp",
                "apps/desktop/src/portable/protection_ui.cpp",
                "apps/desktop/src/portable/vault.cpp",
                "apps/desktop/src/portable/master_password_dialog.cpp")
            add_defines("CROSSDESK_PORTABLE=1")
            add_includedirs("apps/desktop/src")
            add_packages("nlohmann_json")
            add_deps("private_file", "path_manager")
            add_syslinks("User32", {public = true})
        target_end()

        -- Keep the remembered display mode in data\state, not in the registry.
        target("screen_capturer")
            add_defines("CROSSDESK_PORTABLE=1")
            add_includedirs("apps/desktop/src")
            add_deps("path_manager")
        target_end()
        target("crossdesk_session_helper")
            add_defines("CROSSDESK_PORTABLE=1")
            add_includedirs("apps/desktop/src")
        target_end()

        -- Lock screen and UAC access while running as administrator.
        target("crossdesk")
            add_defines("CROSSDESK_PORTABLE=1")
            add_files("apps/desktop/src/portable/temporary_service.cpp")
        target_end()
    end

    -- For the unmodified private_file: the tests add the encryption themselves.
    if not is_config("CROSSDESK_PORTABLE", true) then
        for _, name in ipairs({"portable_vault_test", "portable_protection_test"}) do
            target(name)
                set_kind("binary")
                set_default(false)
                add_deps("private_file")
                add_packages("nlohmann_json", "openssl3")
                add_includedirs("apps/desktop/src")
                add_files("apps/desktop/src/portable/protected_files.cpp",
                    "apps/desktop/src/portable/protection.cpp", "apps/desktop/src/portable/sealed.cpp",
                    "apps/desktop/src/portable/vault.cpp", "apps/desktop/tests/" .. name .. ".cpp")
            target_end()
        end
    end
end
