if is_plat("windows") then
    target("GardnerPeer")
        set_kind("binary")
        set_group("Tests")
        add_includedirs("../encoding")
        add_files("Main.cpp")
        add_deps("SkyrimEncoding", "CommonLib", "TiltedConnect")
        add_packages("tiltedcore", "hopscotch-map", "gamenetworkingsockets", "glm", "mimalloc", "snappy", "libuv")
        add_defines("STEAMNETWORKINGSOCKETS_STATIC_LINK")
end
