# Copyright (C) 2026 Saifelden Mohamed Ismail, VideoLAN
# SPDX-License-Identifier: LGPL-2.1-or-later

foreach name : ['audio_text', 'audio_rti', 'audio_menu_pages', 'audio_menu_walk', 'vm_walk']
    test(name, executable(name, name + '.c',
        include_directories: dvdnav_inc_dirs,
        dependencies: [dvdnav_internal_dep],
        build_by_default: false))
endforeach
