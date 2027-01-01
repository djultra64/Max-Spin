# Game USA only. Keep the allocator, state flush and publication epilogues,
# replace only the reviewed encoder bodies in derived files. djultra64
function(topspin_match_scene sources)
    set(inputs "${${sources}}")
    set(hash_001808F0 b26caa14299dab71fba7e8768a18166d62f9b555132d5c0d326282ed8a402a5d)
    set(hash_0005C3B0 6be5298a0737867c8ffdb3d818bfb754d89730e395ce42d3b0587e2c03e85d95)
    set(hash_0005C4A0 ba669755c765bf0062fac028efcdeb03d8a8805ba929acb5e5274e7b3f1752a4)
    set(hash_000645A0 de69e5966e152499511dc8722cb480d2e54167559f1b61a1679633741bddd3a0)
    set(hash_001A9E70 10aaa384658b70dbf0af1d410b7d2905b24c0b5ee86b9fb78a33850ff6217459)
    set(hash_001AA090 a7cbd04521cd317a2918f8ded1f1455f946e4cb1638bbc056b3b948a679b65e6)
    set(hash_001AE050 7bbcaa738ba74bc19b4c76eba5271a377cd48a369d4ff445deb85d741e69f539)
    set(hash_001AE520 c3178fc34aa2452f0cf86bb632e9797897b731cef3e83926c425b0d1db4ed341)
    set(hash_001AA290 b3f1370b73fb99a72d5de937339d151632c692f41a4e10cc6d99ee57989f200d)
    set(hash_001AB610 2beab4cbb72d63a14e0c2811e89e0e19e3eee4110920c74d55348932f282cca0)
    set(hash_001B5B40 e9f998150eaca83b94784a9033da8d633bd76ea50ceaadf157cbeb5605512c1b)
    set(hash_001B2850 7f01b010567d51f412ebe50e1f9cb22c9cf430b9e1611409502896ef5e6cd581)
    set(hash_001AAC50 c562b62e6aaf5ef01c10be8e53c521a2d52f403402cf730db6f543ec6a970790)
    set(hash_001AC5D0 0cd0c6b5d328f3ff73d155e230839b5732bbc8cd85369b4bcd0509f99f62b2b2)
    set(hash_001ABD40 b3071091b8e90d8ed08044d12829888f626fd534b092f52d78f000342f04f224)
    set(hash_001B6060 1ebc65e7ce4f0d0af2c3a0dbb35057427cd3b09ae6417d118bf9696dd9071867)
    set(hash_001A8800 455641cead2137c6d837128cc0a87000475718069098ae4140a1ee99f6e317e3)
    set(hash_001A8A80 5ea7bc6d1dbcc730d30ab03b2d5859a4a6cb9608fef102c6f7b44c9fdfcc1ff5)
    set(hash_001A9660 c08b94f6c105ad5e06c1610feeda19dd8fe8e187ef9cfe35551644308d458ab9)
    set(hash_001AC6A0 c3e9efe8f7bfed6bf51f3b90de4fcd7e367ae1fb1598e534361923bfe0774a88)
    set(hash_001AF570 10803137a45f747055fd3850d3325e45054b2634c108a7241d917d59fe016c39)
    set(hash_001B6250 b91806f00cc68972243e2147514140878d470d98af637345c36e7e60b3311f8d)
    set(hash_001AB010 5fe416c110d4acb5a06f9beaa5e2d8c1374d76bf30c0ac10cdd2c2aba93b5e4c)
    set(hash_001B4CD0 3834f8e9d1e36ccadfb484297839f0821a4f62b2b4d45cc46ff08c67e95f4409)
    set(hash_001A91C0 3eb32c30cb60193e7928dca59ead8927c963c4778d888342f891a0fe75fae59e)
    set(hash_001B26B0 71b626fab5ab20304810c09745450c3f4a36bef6a6b035ba1098b6bb9f57d902)
    set(hash_00060190 1f31f8d768ed3db0be7d6de8abc7848be077bf3494f98c8c0407a5db017eb807)
    set(hash_000643E0 78d10b2f2699319629bc083d5d798a6647cc21dfad9de1bab3249d286003b4d0)
    set(hash_001848F5 fef2931905d56ee331371b4ef08df78f63030ea6647fbb7f9a808fa70f53c170)
    set(hash_001850F3 ee5338851b0cc6109ab0fe3e2c2367f5d359defb8fcf2488bdbd71b20c8b4d49)
    set(hash_001AB230 46d4961b9b9551e0886d5c712a1aaf6d6f0e7f26b35a20ea2eeb1742c2998e9e)
    set(hash_001AB290 fd8284336d32c433a0c12765863ffffb12aabf076af9cb8315513d14df6e4471)
    set(hash_001AB300 12707ef1b9257960d8ac5479fe6b06f3436080ef3e84f05ec7812caeb8825cd8)
    set(hash_001AB4C0 0cc2ceba99f7509567de72e760a019c2184e6c19ea6fb0f9d9c886fb58ae414a)
    set(hash_000735D0 b5306d0f26055dde14c957ed610d10c94257c55d460b03f6c2478b05e9f32b01)
    set(hash_00074520 3ac56a940bed57e343eb7d438716543a89b09b52febf18f85a543575c353ef82)
    set(hash_000793D0 6a659762e17db3cb107603a36ea75e312f9684d80f77b1bbf045814022c86dc7)
    set(hash_000797F0 359f475a45a8a7ff6f7bd2366a22b9564a4b5c59270ed6824d848b6836e496ac)
    set(hash_0006CAF0 8ac97d947a88967a8936cba7a9eeb7355078e77961048f0d4cd8b027a8434b4b)
    set(hash_00078420 3f988b75495a787566f417fe75743009890e791253634d81475c6eee32ddeb93)
    set(hash_00078B80 4e7b80c1fc78074a9cae7a369e789330394f5140f119e61ea63999faacf03832)
    set(hash_00135550 68d6ad605bfd2a119b51675b345c7e0b4086d76c1f0d1694d979d205a1bd215b)
    set(hash_001397B0 9c9005377e953c9e6106d235c2cd2b971b998430d5dbb88c3068e1046b33f6c4)
    set(hash_0013A000 ba1fa9c621ba8b69bcbbc441bb5ae2911f2e9899ae0d8cc40f80c62aba6f135b)
    set(hash_001B4980 dabd6f08b802847f3866b1447139a48bcba689af7378a68a2fe876d3de210eab)
    set(hash_001B4AF0 26f7a7808ecb61954e2e2a558fdd1eade1d56e28fbb6261381174dd0e84b1297)
    set(hash_001B4C30 3a8940ba7f84ab0ab9942c1607c4287b653db17059c4ab6dcfb317d380c9f320)
    set(hash_001B5020 6cadbdaf67d6221c6a756a98d1ecf1cfb25376c7ee48b3717a3e2590a6e37e00)
    set(hash_001B5060 a53787f917ad90cc01364ee0afd856fe909df3d553dfe07572c6f3f8943f05f6)
    set(hash_001AAEB0 aab328463a72063f601bf1cecf71547d84be98c998d0275386dc8a192c14cacb)
    set(hash_001AAF10 0bcf31372807be70146250e8bf0ba069ea642cf2cbd245088e48510f7fdb1a65)
    set(hash_001AAF60 485e305d91baf3c3661bfe4281a04dd69fd9f9a166e5ab2366ce887320000eca)
    set(hash_001AB3A0 fe8c586dadecd294a21da26e389174765526016af225135cd952a697ae853d7b)
    set(hash_001AB520 4a96dd52ec9744e55a566b3959475551f29374926ab2e59a830b9ecfe9434793)
    set(hash_001B11E0 026ba961e3e21de445f8fa50058a513967bd53a3b27eb0ced938facc9a372c75)
    set(hash_001B1560 d1208c6ca8cbb5fc9297b3883ab72dc298d2064457507d43f691721b19fd094b)
    set(hash_001B4330 660cd92d665db79fa61a51a51e5fed1d52baf83667cd1417070f240d5c2fb3dd)
    set(hash_001B5390 3352a3f49f54778eff91fb8446403675c4fbe8a0f7f72dca0b1c0b37495d7699)
    set(hash_001B5C60 92ce5094a086d41b5625db78ba4b0d24c018a8666c304f77fe80269d8c6cae8c)
    set(hash_001B1750 7f9c177695cf59b4479cc400d4a3c7d2a5ddcd29234684641f7fbfe9eb76a533)
    set(suffix_00074520 "_vadb_original")
    set(restore [=[
            memcpy(&xmm0,pose.value[0],16);
            memcpy(&xmm1,pose.value[1],16);
            memcpy(&xmm2,pose.value[2],16);
            memcpy(&xmm3,pose.value[3],16);
            memcpy(&xmm4,pose.value[4],16);
            memcpy(&xmm5,pose.value[5],16);
]=])
    foreach(address IN ITEMS 001808F0 001A9E70 001AA090 001AE050 001AE520 001AA290 0005C3B0 0005C4A0 000645A0 00060190 000643E0 001848F5 001850F3 000735D0 00074520 000793D0 000797F0 001AB010 001B4CD0 001A91C0 001B26B0
                             001AB230 001AB290 001AB300 001AB4C0
                             0006CAF0 00078420 00078B80 00135550 001397B0 0013A000 001B4980 001B4AF0 001B4C30 001B5020 001B5060
                             001AAEB0 001AAF10 001AAF60 001AB3A0 001AB520 001B11E0 001B1560 001B4330 001B5390 001B5C60 001B1750
                             001A8800 001A8A80 001A9660 001AC6A0 001AF570 001B6250
                             001AB610 001B5B40 001B2850 001AAC50 001AC5D0 001ABD40 001B6060)
        set(found FALSE)
        foreach(source IN LISTS inputs)
            get_filename_component(leaf "${source}" NAME)
            if(NOT leaf MATCHES "^recomp_[0-9]+[.]c$")
                continue()
            endif()
            file(READ "${source}" heading LIMIT 512)
            if(heading MATCHES "Functions: [0-9]+ [(](0x[0-9A-Fa-f]+) - (0x[0-9A-Fa-f]+)[)]")
                if(0x${address} LESS CMAKE_MATCH_1 OR 0x${address} GREATER CMAKE_MATCH_2)
                    continue()
                endif()
            endif()
            file(READ "${source}" code)
            string(FIND "${code}" "void sub_${address}${suffix_${address}}(void)\n{" start)
            if(start LESS 0)
                continue()
            endif()
            string(SUBSTRING "${code}" ${start} -1 tail)
            string(FIND "${tail}" "\n}" end)
            math(EXPR size "${end}+2")
            string(SUBSTRING "${tail}" 0 ${size} original)
            string(SHA256 digest "${original}")
            if(found OR NOT digest STREQUAL hash_${address})
                message(FATAL_ERROR "Unreviewed scene producer ${address} (${digest})")
            endif()
            if(address MATCHES "^(001A8800|001A8A80|001A9660|001AC6A0|001AF570|001B6250|001AC5D0|001ABD40|001B6060)$")
                set(changed "${original}")
                string(REPLACE "= 0x80200;" "= topspin_scene_tag(PC_SCENE_CLIP,2,0x80200);" changed "${changed}")
                string(REPLACE "= 0x40208;" "= topspin_scene_tag(PC_SCENE_TARGET,1,0x40208);" changed "${changed}")
                string(REPLACE "= 0x4020C;" "= topspin_scene_tag(PC_SCENE_PITCH,1,0x4020C);" changed "${changed}")
                string(REPLACE "= 0x40210;" "= topspin_scene_tag(PC_SCENE_COLOR,1,0x40210);" changed "${changed}")
                string(REPLACE "= 0x40214;" "= topspin_scene_tag(PC_SCENE_DEPTH,1,0x40214);" changed "${changed}")
                string(REPLACE "= 0x81D98;" "= topspin_scene_tag(PC_SCENE_CLEAR,2,0x81D98);" changed "${changed}")
                string(REPLACE "= 0xC1D8C;" "= topspin_scene_tag(PC_SCENE_CLEAR,3,0xC1D8C);" changed "${changed}")
                string(REPLACE "= 0x40110;" "= topspin_scene_tag(PC_SCENE_BARRIER,1,0x40110);" changed "${changed}")
                string(REPLACE "= 0x40100;" "= topspin_scene_tag(PC_SCENE_NOTICE,1,0x40100);" changed "${changed}")
                string(REPLACE "= 0x4012C;" "= topspin_scene_tag(PC_SCENE_COMPLETE,1,0x4012C);" changed "${changed}")
                string(REPLACE "= 0x40130;" "= topspin_scene_tag(PC_SCENE_PRESENT,1,0x40130);" changed "${changed}")
                string(REPLACE "= 0x81D8C;" "= topspin_scene_tag(PC_SCENE_CLEAR_VALUES,2,0x81D8C);" changed "${changed}")
            elseif(address STREQUAL "001808F0")
                string(REPLACE "loc_00180950: ;" [=[
    {
        PcAssetBlock b={MEM32(esp+0x38),MEM32(esp+0x30),MEM32(esp+0x34),
            MEM32(esp+0x1C),MEM32(esp+0x2C),ebp,MEM32(esp+0x10),
            MEM32(esp+0x14),MEM32(esp+0x18),eax,edx,MEM32(esp+0x28)};
        if (topspin_scene_unpack(&b)) {
            ebp=b.input;
            MEM32(esp+0x10)=ebx=b.available;
            MEM32(esp+0x14)=b.output;
            MEM32(esp+0x18)=b.space;
            MEM32(esp+0x28)=b.match;
            eax=b.count;
            edx=b.bits;
            if (b.space<258 || b.available<10) goto loc_00180B51;
        }
    }
loc_00180950: ;]=] changed "${original}")
            elseif(address STREQUAL "001B5390")
                string(REPLACE "loc_001B54A3: ;" [=[loc_001B54A3: ;
    if (!g_df) {
        uint32_t end=topspin_scene_surface(eax,ebp);
        if (end) {
            eax=end-0xF0;
            edx=MEM32(ebp+0xDC);
            goto scene_surface_end;
        }
    }]=] changed "${original}")
                string(REPLACE "    MEM32(eax + 0xEC) = ecx;" "    MEM32(eax + 0xEC) = ecx;\nscene_surface_end: ;" changed "${changed}")
                string(REPLACE "= 0x80288;" "= topspin_scene_tag(PC_SCENE_FINAL,2,0x80288);" changed "${changed}")
            elseif(address STREQUAL "001B4330")
                string(REPLACE "loc_001B480A: ;" [=[loc_001B480A: ;
    if (!g_df) {
        uint32_t end=topspin_scene_layers(eax,esp+0x3c,esi);
        if (end) {
            ecx=end;
            esi=MEM32(esp+0xcc);
            edi=MEM32(esp+0x34);
            goto scene_layers_end;
        }
    }]=] changed "${original}")
                string(REPLACE "    ecx = eax + 0x98;" "    ecx = eax + 0x98;\nscene_layers_end: ;" changed "${changed}")
            elseif(address STREQUAL "001B1560")
                string(REPLACE "    MEM32(eax) = edx;" "    MEM32(eax) = topspin_scene_sampler(edx);" changed "${original}")
                string(REPLACE "    MEM32(eax + 0xC) = ecx;" "    MEM32(eax + 0xC) = topspin_scene_padding(ecx);" changed "${changed}")
            elseif(address STREQUAL "001B11E0")
                string(REPLACE "= 0x41E70;" "= topspin_scene_tag(PC_SCENE_SAMPLING,1,0x41E70);" changed "${original}")
            elseif(address STREQUAL "001B1750")
                string(REPLACE "= 0x80288;" "= topspin_scene_tag(PC_SCENE_FINAL,2,0x80288);" changed "${original}")
            elseif(address MATCHES "^(001AAEB0|001AAF10|001AAF60|001AB3A0|001AB520)$")
                # Keep the original storage size and revision increments.
                # The second marker becomes a zero source tag for uniform rows.
                if(address MATCHES "^(001AAEB0|001AAF10)$")
                    set(words 4)
                elseif(address STREQUAL "001AAF60")
                    set(words 16)
                elseif(address STREQUAL "001AB3A0")
                    set(words 12)
                else()
                    set(words 8)
                endif()
                math(EXPR length "${words}+2")
                string(REPLACE "= 0x41EA4;" "= topspin_scene_tag(PC_SCENE_ROWS,${length},0x41EA4);" changed "${original}")
                string(REGEX REPLACE "= (0x[1-4]00B80);" "= topspin_scene_padding(\\1);" changed "${changed}")
            elseif(address STREQUAL "001B2850")
                string(REPLACE "= 0x401760;" "= topspin_scene_tag(PC_SCENE_LAYOUT,16,0x401760);" changed "${original}")
            elseif(address STREQUAL "001AAC50")
                # The constant list stores one cursor, followed by blocks
                # of one to eight rows. Keep the original storage footprint.
                string(REPLACE "= 0x41EA4;" "= topspin_scene_tag(PC_SCENE_CONSTANT_CURSOR,1,0x41EA4);" changed "${original}")
                string(REPLACE "MEM32(ebp) = eax;" "MEM32(ebp) = topspin_scene_tag(PC_SCENE_CONSTANTS,ebx*4,eax);" changed "${changed}")
            elseif(address MATCHES "^(001B5C60|001AB610|001B5B40)$")
                string(REPLACE "= 0x81E94;" "= topspin_scene_tag(PC_SCENE_MODE,2,0x81E94);" changed "${original}")
                string(REPLACE "= 0x41E94;" "= topspin_scene_tag(PC_SCENE_MODE,1,0x41E94);" changed "${changed}")
                string(REPLACE "= 0x41EA0;" "= topspin_scene_tag(PC_SCENE_SELECT,1,0x41EA0);" changed "${changed}")
            elseif(address STREQUAL "001B4C30")
                # Preserve the caller's final registers, including the last
                # 256-vertex chunk's base and the exhausted loop counter.
                string(REPLACE "loc_001B4C56: ;" [=[loc_001B4C56: ;
    {
        uint32_t first=MEM32(esp+0x14);
        uint32_t next=topspin_scene_range(eax,MEM32(esp+0x10),first,edi);
        if (next) {
            if (edi>256) edx=0;
            ecx=first+((edi-1)&~255u);
            eax=next-0x18;
            goto scene_range_end;
        }
    }]=] changed "${original}")
                string(REPLACE "    POP32(esp, edi);" "scene_range_end: ;\n    POP32(esp, edi);" changed "${changed}")
            elseif(address MATCHES "^(0006CAF0|00078420|00078B80|00135550|001397B0|0013A000|001B4980|001B4AF0|001B5020|001B5060)$")
                string(REPLACE "MEM32(eax) = 0x417FC;" "MEM32(eax) = topspin_scene_boundary();" changed "${original}")
                if(address MATCHES "^(00078420|001397B0)$")
                    string(REPLACE "MEM32(edx) = eax;" "MEM32(edx) = topspin_scene_block(eax);" changed "${changed}")
                    # The earlier ecx write points at the storage for a
                    # subsequent vertex block. Only the last one is its size.
                    string(FIND "${changed}" "MEM32(ecx) = eax;" block REVERSE)
                    string(SUBSTRING "${changed}" 0 ${block} prefix)
                    string(SUBSTRING "${changed}" ${block} -1 tail)
                    string(REPLACE "MEM32(ecx) = eax;" "MEM32(ecx) = topspin_scene_block(eax);" tail "${tail}")
                    set(changed "${prefix}${tail}")
                elseif(address STREQUAL "001B4980")
                    string(REPLACE "MEM32(ecx) = edx;" "MEM32(ecx) = topspin_scene_block(edx);" changed "${changed}")
                elseif(address STREQUAL "001B4AF0")
                    string(REPLACE "MEM32(ecx) = esi;" "MEM32(ecx) = topspin_scene_block(esi);" changed "${changed}")
                endif()
            elseif(address STREQUAL "001AB230")
                string(REPLACE "    MEM32(eax) = 0x41E9C;" [=[    if (!g_df) {
        uint32_t next=topspin_scene_program(eax,ecx,edi+0x114,esi,1);
        if (next) {
            ebx=(next-eax)/4;
            ecx=0;
            goto scene_shader_end;
        }
    }
    MEM32(eax) = 0x41E9C;]=] changed "${original}")
                string(REPLACE "    POP32(esp, edi);" "scene_shader_end: ;\n    POP32(esp, edi);" changed "${changed}")
            elseif(address STREQUAL "001AB290")
                string(REPLACE "    MEM32(eax) = 0x41E9C;" [=[    if (!g_df) {
        uint32_t next=topspin_scene_program(eax,edx,ecx+4,ebx,0);
        if (next) {
            eax=next;
            ecx=0;
            edx=4*((ebx-1)%32+1);
            goto loc_001AB2EC;
        }
    }
    MEM32(eax) = 0x41E9C;]=] changed "${original}")
            elseif(address STREQUAL "001AB4C0")
                string(REPLACE "    MEM32(eax) = 0x41E9C;" [=[    if (!g_df) {
        uint32_t next=topspin_scene_program(eax,0,edx,ecx,0);
        if (next) {
            eax=next;
            edx=4*((ecx-1)%32+1);
            ecx=0;
            goto loc_001AB4F3;
        }
    }
    MEM32(eax) = 0x41E9C;]=] changed "${original}")
            elseif(address STREQUAL "001AB300")
                string(REPLACE "    MEM32(eax) = 0x41EA0;\n    MEM32(eax + 4) = ecx;" [=[    if (!topspin_scene_select(eax,ecx)) {
        MEM32(eax) = 0x41EA0;
        MEM32(eax + 4) = ecx;
    }]=] changed "${original}")
                string(REPLACE "= 0x81E94;" "= topspin_scene_tag(PC_SCENE_MODE,2,0x81E94);" changed "${changed}")
            elseif(address STREQUAL "00060190")
                string(REPLACE "loc_00060228: ;" [=[loc_00060228: ;
    if (!g_df && topspin_scene_remap(ebx,MEM32(ebx+0x50)+64,esi,1,NULL)) {
        eax=esi;
        edx=esi*64;
        ecx=MEM32(ebx+0x104);
        if (MEM16(ecx+2*(esi-1))!=0xffff) ecx=0;
        goto loc_00060264;
    }]=] changed "${original}")
                string(REPLACE "loc_00060296: ;" "loc_00060296: ;
    {
        PcPoseExit pose;
        if (!g_df && topspin_scene_remap(ebx,edx,esi,0,&pose)) {
${restore}            edi=MEM32(esp+0x24);
            eax=esi*96;
            goto loc_00060309;
        }
    }" changed "${changed}")
            elseif(address MATCHES "^(001A9E70|001AA090|001AE050|001AE520)$")
                # Only these verified functions poll the command and record cursors.
                # An offscreen or dummy channel still owns its own ordinary memory.
                set(changed "${original}")
                foreach(base IN ITEMS eax ecx edx)
                    string(REPLACE "= MEM32(${base} + 0x44);"
                        "= (pc_port_active() && ${base} == 0xfd800000u) ? pc_port_consumed() : MEM32(${base} + 0x44);"
                        changed "${changed}")
                    string(REPLACE "= MEM32(${base} + 0x400B10);"
                        "= (pc_port_active() && ${base} == 0xfd000000u) ? pc_port_record() : MEM32(${base} + 0x400B10);"
                        changed "${changed}")
                endforeach()
            elseif(address STREQUAL "001AA290")
                string(REPLACE "    MEM32(eax) = 0x4A310;" [=[    if (topspin_game_signal(eax,edi)) {
        ecx=0x41D90;
        goto scene_fence_ready;
    }
    MEM32(eax) = 0x4A310;]=] changed "${original}")
                string(REPLACE "    topspin_pb_lineage_fence_birth(eax,edi);" "    topspin_pb_lineage_fence_birth(eax,edi);
scene_fence_ready: ;" changed "${changed}")
            elseif(address STREQUAL "000645A0")
                string(REPLACE "loc_00064850: ;" [=[loc_00064850: ;
    if (!g_df) {
        unsigned skip=topspin_scene_scaled(MEM32(MEM32(esp+0x74)+4),ebx,
            MEM32(esp+0x28),MEM32(esp+0x78),MEM32(esp+0x2c),MEM32(esp+0x70),
            g_fp_control_word&0x300);
        if (skip) {
            MEM32(esp+0x2c)+=skip;
            MEM32(esp+0x50)+=16*skip;
            MEM32(esp+0x20)=edx+=12*skip;
            MEM32(esp+0x24)=edi+=64*skip;
        }
    }]=] changed "${original}")
            elseif(address STREQUAL "0005C3B0" OR address STREQUAL "0005C4A0")
                if(address STREQUAL "0005C3B0")
                    set(anchor "loc_0005C3D0: ;")
                    set(interpolation "0,0")
                else()
                    set(anchor "loc_0005C4D8: ;")
                    set(interpolation "1,ebp")
                endif()
                string(REPLACE "${anchor}" "    if (!g_df) {
        unsigned skip=topspin_scene_tracks(esi,edi,ebx,${interpolation},g_fp_control_word&0x300);
        edi+=6*skip;
        esi+=16*skip;
        ebx-=skip;
    }
${anchor}" changed "${original}")
            elseif(address STREQUAL "000643E0")
                string(REPLACE "loc_000644DF: ;" "loc_000644DF: ;
    {
        PcPoseExit pose;
        if (topspin_scene_hierarchy(MEM32(ebp+4),ebx,MEM32(esp+0x14),eax,g_fp_control_word&0x300,&pose)) {
${restore}            ecx=MEM32(esp+0x14)+64*eax;
            edx=16*eax;
            goto loc_00064589;
        }
    }" changed "${original}")
            elseif(address STREQUAL "001848F5")
                string(REPLACE "loc_001848F5: ;" "loc_001848F5: ;
    {
        PcPoseExit pose;
        if (topspin_scene_compose(MEM32(esp),MEM32(esp+4),MEM32(esp+8),MEM32(esp+12),&pose)) {
${restore}            eax=ecx=MEM32(esp+4);
            esp+=16;
            return;
        }
    }" changed "${original}")
            elseif(address STREQUAL "001850F3")
                string(REPLACE "loc_001850F3: ;" [=[loc_001850F3: ;
    if (topspin_scene_rotation(MEM32(esp),MEM32(esp+4),MEM32(esp+8),g_fp_control_word&0x300)) {
        eax=MEM32(esp+4);
        esp+=12;
        return;
    }]=] changed "${original}")
            elseif(address STREQUAL "001B26B0")
                string(REPLACE "loc_001B271F: ;" [=[loc_001B271F: ;
    {
        uint32_t tail;
        uint32_t next=topspin_scene_streams(eax,MEM32(esp+0x10),ebp,edi,ebx&0x10,&tail);
        if (next) {
            ecx=next;
            edx=tail;
            if (edi) goto loc_001B2831;
            goto loc_001B27B8;
        }
    }]=] changed "${original}")
            elseif(address STREQUAL "000735D0")
                string(REPLACE "    MEM32(esp + 0x14) = ebp;" [=[    MEM32(esp + 0x14) = ebp;
    if (topspin_scene_points(ebp,MEM32(esp+0x44),MEM32(esp+0x4c),
                             MEM32(esp+0x50),MEM32(esp+0x54))) goto loc_0007379A;]=] changed "${original}")
            elseif(address STREQUAL "00074520")
                string(REPLACE "loc_00074545: ;" [=[loc_00074545: ;
    if (!g_df) {
        uint32_t last=topspin_scene_palette(edi,MEM32(ebp+8),MEM32(ebp+12),MEM32(ebp+16));
        if (last) {
            edx=last;
            ecx=0;
            eax=MEM32(ebp+16);
            goto loc_00074589;
        }
    }]=] changed "${original}")
            elseif(address STREQUAL "000793D0" OR address STREQUAL "000797F0")
                set(changed "${original}")
                # Preserve the observable tail of the last matrix operation
                # in the generated caller, including its six vector registers.
                foreach(mode IN ITEMS WORLD LOCAL IN_PLACE)
                    if(mode STREQUAL "WORLD")
                        set(label 00079813)
                        set(world "MEM32(esp+0x14)")
                        set(tail "ecx=MEM32(ebx+0xcc)+64*(eax-1); goto loc_00079851;")
                    elseif(mode STREQUAL "LOCAL")
                        set(label 000797BA)
                        set(world 0)
                        set(tail "ecx=MEM32(ebx+0xc4)+64*(eax-1); edx=MEM32(ebx+0xcc)+64*(eax-1); goto loc_000797E5;")
                    else()
                        set(label 00079788)
                        set(world 0)
                        set(tail "ecx=MEM32(ebx+0xcc)+64*(eax-1); goto loc_000797AD;")
                    endif()
                    string(REPLACE "loc_${label}: ;" "loc_${label}: ;
    {
        PcPoseExit pose;
        if (!g_df && topspin_scene_pose(ebx,${world},PC_POSE_${mode},&pose)) {
${restore}            eax=MEM32(ebx+0xC0);
            ${tail}
        }
    }" changed "${changed}")
                endforeach()
            elseif(address STREQUAL "001A91C0")
                string(REPLACE "    MEM32(eax) = edx;\n    MEM32(eax + 4) = 0;" [=[    if (!topspin_scene_texture(eax,esi,0,0,0,0)) {
        MEM32(eax) = edx;
        MEM32(eax + 4) = 0;
    }]=] changed "${original}")
                string(REPLACE "    edi = esi + 0x206C;" [=[    {
        uint32_t size=MEM32(ebx+0x10);
        uint32_t next=topspin_scene_texture(eax,esi,ebx,edx,ecx,size);
        if (next) {
            edi=next;
            if (size) edx=(((size>>24)+1)<<6)<<16;
            goto loc_001A92DB;
        }
    }
    edi = esi + 0x206C;]=] changed "${changed}")
            elseif(address STREQUAL "001AB010")
                # Short writes have identical length. Preserve the return
                # registers of the title's forward copy, including its tag.
                string(REPLACE "loc_001AB02A: ;" [=[loc_001AB02A: ;
    if (!g_df) {
        uint32_t next=topspin_scene_rows(edi,ecx,esi,eax,MEM32(esp+8));
        if (next) {
            edi=next;
            if (eax==16) {
                /* The full matrix path clobbers the eight MMX registers,
                 * leaves ecx intact and returns zero after one block. */
                mm0=MMX_MEM(esi);      mm1=MMX_MEM(esi+8);
                mm2=MMX_MEM(esi+16);   mm3=MMX_MEM(esi+24);
                mm4=MMX_MEM(esi+32);   mm5=MMX_MEM(esi+40);
                mm6=MMX_MEM(esi+48);   mm7=MMX_MEM(esi+56);
                eax=0;
            } else {
                eax=(eax<<18)|0xB80;
                ecx=0;
            }
            goto loc_001AB04D;
        }
    }]=] changed "${original}")
            else()
                string(REPLACE "loc_001B4CD0: ;" "    PcSceneState scene;\n    uint32_t reservation;\nloc_001B4CD0: ;" changed "${original}")
                string(REPLACE "    eax = MEM32(esi + 0x1C);" [=[    eax = MEM32(esi + 0x1C);
    topspin_scene_snapshot(&scene,esi,eax);]=] changed "${changed}")
                string(REPLACE "    PUSH32(esp, 0x209);" [=[    reservation=topspin_scene_reserve(MEM32(ebp+8),MEM32(ebp+12),MEM32(0x1BBBC0));
    PUSH32(esp,reservation);]=] changed "${changed}")
                string(REPLACE "    ebx = eax;\n    MEM32(ebx) = 0x417FC;" [=[    ebx = eax;
    if (!g_df) {
        uint32_t next=topspin_scene_draw(ebx,ecx,edx,MEM32(ebp+0x10),&scene,reservation);
        if (next) {
            ebx=next-8;
            ecx=MEM32(ebp-8);
            goto scene_publish;
        }
    }
    MEM32(ebx) = 0x417FC;]=] changed "${changed}")
                string(REPLACE "    MEM32(ebx + 4) = 0;\n    eax = MEM32(ecx + 8);" [=[    MEM32(ebx + 4) = 0;
scene_publish: ;
    eax = MEM32(ecx + 8);]=] changed "${changed}")
            endif()
            if(original MATCHES "0x40001818" AND NOT changed MATCHES "topspin_scene_block")
                message(FATAL_ERROR "Missing inline producer ${address}")
            endif()
            if(changed STREQUAL original)
                message(FATAL_ERROR "Missing scene branch for ${address}")
            endif()
            string(REPLACE "${original}" "${changed}" code "${code}")
            set(derived "${CMAKE_CURRENT_BINARY_DIR}/scene/game/${address}/${leaf}")
            file(CONFIGURE OUTPUT "${derived}" CONTENT "#include \"match_scene.h\"\n${code}" @ONLY)
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
            list(FIND inputs "${source}" position)
            list(REMOVE_AT inputs ${position})
            list(INSERT inputs ${position} "${derived}")
            set(found TRUE)
        endforeach()
        if(NOT found)
            message(FATAL_ERROR "Missing Game scene producer ${address}")
        endif()
    endforeach()
    set(${sources} "${inputs}" PARENT_SCOPE)
endfunction()
