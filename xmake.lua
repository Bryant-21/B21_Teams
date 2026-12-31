
includes("lib/commonlibf4")
includes(path.join(os.getenv("FUSIONFRAMEWORK_DIR") or "extern/fusion-framework-fo4", "xmake.lua"))

set_project("B21_Teams")
set_version("4.1.0")
set_languages("c++23")
set_encodings("utf-8")
set_warnings("allextra")

add_rules("mode.debug", "mode.releasedbg")
add_rules("plugin.vsxmake.autoupdate")
set_defaultmode("releasedbg")

add_requires("spdlog v1.16.0", { configs = { header_only = false, wchar = true, std_format = true } })
add_requires("nlohmann_json")
target("B21_Teams")
    add_rules("commonlibf4.plugin", {
        name = "B21_Teams",
        author = "B21",
        description = "Lead companion, Dogmeat and up to sixteen light companions as one team"
    })
    set_basename("B21_Teams")
    set_installdir("$(projectdir)")
    add_files("src/**.cpp")
    add_headerfiles("src/**.h")
    add_includedirs("src")
    add_packages("spdlog", "nlohmann_json", "libdeflate")
    add_syslinks("windowscodecs", "ole32")  -- WIC decodes the companion icons
    add_defines("COMMONLIB_RUNTIMECOUNT=3")
    fusionframework_use()
    fusionui_use()
    add_includedirs("include")
    add_rules("utils.bin2c", { extensions = { ".toml" } })
    add_files("B21_Teams.toml")
    add_shflags("/PDBALTPATH:B21_Teams.pdb", { force = true })
    add_shflags("/PDBSTRIPPED:$(builddir)/B21_Teams.stripped.pdb", { force = true })
    set_pcxxheader("src/pch.h")

    after_build(function (target)
        local plugin_dir = path.join(os.projectdir(), "F4SE/Plugins")
        os.mkdir(plugin_dir)
        os.cp(target:targetfile(), plugin_dir)
        os.cp(path.join(os.projectdir(), "B21_Teams.toml"), plugin_dir)
        if os.isdir(path.join(os.projectdir(), "assets/translations")) then os.cp(path.join(os.projectdir(), "assets/translations/B21_Teams_*.txt"), plugin_dir) end
        os.mkdir(path.join(plugin_dir, "B21_Teams/Icons"))
        os.cp(path.join(os.projectdir(), "icons/Curated.json"), path.join(plugin_dir, "B21_Teams/Icons"))
        if os.isfile(target:symbolfile()) then
            os.cp(target:symbolfile(), plugin_dir)
        end
    end)

