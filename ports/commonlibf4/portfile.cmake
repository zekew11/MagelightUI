# Overlay port for CommonLibF4, pinned to alandtse/CommonLibF4 15f504ea (2026-11-08).
#
# Why this fork (PortingPlan.md D2, sections 2.1-2.2): it is MIT throughout, with MIT
# dependencies (rsm-mmio, spdlog). libxse/commonlibf4 is GPL-3.0-or-later since 2026-07-26,
# and since 2025-05-03 its REL/REX layer comes from libxse/commonlib-shared, GPL-3.0 from its
# first commit; that repo's "Modding Exception" covers linking with the game's code, not a
# plugin's own, so no libxse commit since May 2025 may go into the plugin. No GPL code here.
#
# Built for Old-Gen and Next-Gen ids (ENABLE_FALLOUT_F4, ENABLE_FALLOUT_NG): REL::RelocationID
# picks the OG id on 1.10.163 and the NG id after it; Anniversary (1.11.x, D1) uses the NG id
# space wherever an address did not move. VR is off (D3). Magelight's own addresses live in its
# game seam with an id per runtime; never call an inline function of this library whose id is
# missing on one of them (PortingPlan.md 2.2). With OG off, a RelocationID gave the NG id on OG
# too, which the OG address library lacks (Phase 10c).
#
# Patches (each upstreamable; "MG:" marks every changed line):
#   0001  IDDB::id2offset demands an exact id match on flat too (it did only on VR, so an id
#         the bin lacks resolved to the NEXT id's offset), and IDDB::try_id2offset, the same
#         lookup returning nullopt, so the seam can turn a feature off instead of failing.
#   0002  1.11.x classifies as NG (by build alone 1.11.137 / 1.11.159 read as Old-Gen),
#         Module::IsAE(), and the RUNTIME_1_11_* constants (RUNTIME_LATEST = 1.11.240).
#   0003  MemoryManager::GetSingleton on AE: the NG id 2193197 is not in the AE bin, so every
#         RE::malloc (each game-heap `new`, a Papyrus NativeFunction's included) failed; AE uses
#         4471522 (powerof3/CommonLibF4, MIT, as the hint; disassembled in Phase 0.7).

vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO alandtse/CommonLibF4
    REF 15f504eacd90df1e586767c02f21a5f329c3f821
    SHA512 1261b6b5fe038f23c1368338835a7faa4d0422788462853cb1d2fd04178d1fa206bbbba120b85649f22e6afba24ff7d832731a2688c37c99018506b3b1945ca8
    HEAD_REF master
    PATCHES
        0001-exact-match-id-lookup.patch
        0002-ae-runtime.patch
        0003-ae-memory-manager.patch
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}/CommonLibF4"
    OPTIONS
        -DBUILD_TESTS=OFF
        -DF4SE_SUPPORT_XBYAK=OFF
        -DENABLE_FALLOUT_F4=ON
        -DENABLE_FALLOUT_NG=ON
        -DENABLE_FALLOUT_VR=OFF
)

vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME CommonLibF4 CONFIG_PATH lib/cmake/CommonLibF4)
vcpkg_copy_pdbs()

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")

file(
    INSTALL "${SOURCE_PATH}/LICENSE"
    DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}"
    RENAME copyright
)
