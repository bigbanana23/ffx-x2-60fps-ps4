/* Links the runtime at its runtime address (game loads at 0x400000, ASLR off). Imports: build/imports.ld. */
BASE = 0x400000;
INCLUDE imports.ld

Sg_MainLoop     = BASE + 0x344100;
game_flip_rate  = BASE + 0xaa6c80;
game_backlog    = BASE + 0x1327314;
game_exec       = BASE + 0x9f823d;
game_map_owner  = BASE + 0xe6f8a0;
game_event_id   = BASE + 0xa05df0;
game_video      = BASE + 0xaa7428;
cam_finalize    = BASE + 0x2bb7c0;
cam_commit      = BASE + 0x10f480;
cam_fovcommit   = BASE + 0x2bb560;
game_view       = BASE + 0x18a15b40;
game_cam_src2   = BASE + 0x18a15b8c;
game_cam_src3   = BASE + 0x18a15b94;
game_cam_blocks = BASE + 0x189ea3e0;
act_drawmain    = BASE + 0x32fe00;
game_actors     = BASE + 0x18c24bd0;
game_actor_count = BASE + 0x18c29160;
game_btl_seed9  = BASE + 0x12cad64;    /* Btl_Rand 0x2a00b0 seed table 0x12cad40, stream 9 */
game_fx_ctr_a   = BASE + 0x18b16700;   /* effect clocks, inc'd at 0x2f3990 / 0x2f3999 */
game_fx_ctr_b   = BASE + 0x18b89ba4;
game_ppp_rng    = BASE + 0x9e4080;     /* effects' random state, float 1.0..2.0 with a 23 bit LFSR (0x242d90) */
game_cam_ease   = BASE + 0x1327745;    /* exec==0 fallback camera ease gate (cmp at 0x345403) */
mag_dispatch    = BASE + 0x27a990;
game_btl_count  = BASE + 0x272440;     /* MAG-032: dispatch internals (overlay count, battle chr, current MagicFile) */
game_btl_chr    = BASE + 0x272550;
game_magic_cur  = BASE + 0x5a4ba0;
game_ov_flag    = BASE + 0x12ca100;    /* "inside overlay call" flag */
game_ov_state   = BASE + 0x12ca10c;    /* global overlay state byte / object */
game_ov_obj     = BASE + 0x12ca110;
lim_step        = BASE + 0x3264a0;     /* Ch_StepMotion(actor, full) */
lim_seq         = BASE + 0x339290;     /* Ch_SeqFrame(actor) */
lim_motev       = BASE + 0x32aa00;     /* Ch_MotevDispatch(actor) */
lim_noskel      = BASE + 0x32cc60;     /* Ch_NoSkelPass() */
lim_sync        = BASE + 0x5e7af0;     /* skeleton job sync */
lim_dispatch    = BASE + 0x5e79b0;     /* skeleton job batch (start, mode, span) */
game_half       = BASE + 0x1320c10;    /* half-rate motion switch (cmp at 0x32657e) */
game_freeze     = BASE + 0x1327750;    /* actor freeze byte */
rot_x           = BASE + 0x5e7f60;     /* matrix rotations (dst, src, angle), skeleton job bone loop 0x3297a6 */
rot_y           = BASE + 0x5e81d0;
rot_z           = BASE + 0x5e8450;
cloth_attach    = BASE + 0x328c80;     /* cloth job 0x32fd90: attach(a, 0), sim(a), deform(a) */
cloth_sim       = BASE + 0x335140;
cloth_deform    = BASE + 0x32f560;
/* extras (src/extras.c, build.py --extras) */
enc_roll        = BASE + 0x265e00;     /* random encounter roll (area, zone, dist); only caller 0x37cd34 */
pkt2d_end       = BASE + 0x35a2a0;     /* close + submit the 2D GS packet (called at 0x356e75) */
dbg_locate      = BASE + 0x3577c0;     /* PS2 debug print: cursor (x, y) */
dbg_size        = BASE + 0x3578a0;     /* glyph size, s >> 5 px */
dbg_color       = BASE + 0x357840;     /* r, g, b */
dbg_bold        = BASE + 0x357820;
dbg_print       = BASE + 0x357c80;     /* variadic, al = vector arg count */
game_dbg_state  = BASE + 0x132a648;    /* debug print state 0x132a648..0x132a690 */
game_btl_state  = BASE + 0x18a10690;   /* battle struct 0x18a10680 + 0x10 (PC 0x0112A8E0): 0 = no battle */
game_del_list   = BASE + 0xe6f2f0;     /* objects to delete at the next scene load: count + max 5 ids */
game_new        = BASE + 0x7c74e0;    /* operator new (PLT), used by the memory overlay 0x17b870 */
txt_ctor        = BASE + 0x15ffd0;     /* Phyre debug text object (0xe0 bytes) */
txt_load        = BASE + 0x1604c0;     /* font + mesh, returns 0 when ok */
txt_set         = BASE + 0x160d80;     /* (t, str): '\n' starts a new line */
txt_pos         = BASE + 0x160680;     /* (t, x, y) floats -> t+0xc8; default (3, 0); overlay 0x17b870 uses (2, 17) */
txt_layout      = BASE + 0x160f60;     /* (t, w, h): matrices; pages pass 1280, 720 */
txt_vis         = BASE + 0x160660;     /* (t, on) -> t+0xc0 */
txt_draw        = BASE + 0x160e00;     /* (t, renderer) */
md_draw         = BASE + 0x17beb0;     /* memory overlay draw (o, renderer), called at 0x13ef5b in the frame draw */
dbs_area        = BASE + 0x2c2570;     /* battle select (extras.c, --battlesel): leftover battle-debug helpers */
dbs_enc         = BASE + 0x2c2590;
dbs_name        = BASE + 0x2c24a0;
game_btl        = BASE + 0x18a10680;   /* battle struct (request +0x12, area +0x1a2a, group +0x1a2c, formation +0x1a2d) */
game_dbs_area   = BASE + 0x9ed1a4;
game_dbs_group  = BASE + 0x12cb4a0;
game_dbs_form   = BASE + 0x12cb4a4;
dm_mgr          = BASE + 0x1927f0;     /* debug menu cheat (extras.c, --dbgmenu): manager getter */
dm_show         = BASE + 0x192820;     /* (mgr, page): page index mod 11, hides all, shows the page */
dm_hide         = BASE + 0x192e10;     /* hides all pages */
game_dm_rep0    = BASE + 0xe7a4c0;     /* key-repeat counters: page 0 handler, page 1, pages 2-9 (acts at >= 3) */
game_dm_rep1    = BASE + 0xe6f8d8;
game_dm_rep     = BASE + 0xe86898;
dmg0 = BASE + 0x18c170; dmh0 = BASE + 0x18fa10;   /* page getters / dead pad handlers (page, input) */
dmg1 = BASE + 0x15e7e0; dmh1 = BASE + 0x15f600;
dmg2 = BASE + 0x1c4400; dmh2 = BASE + 0x1c48c0;
dmg3 = BASE + 0x1c50b0; dmh3 = BASE + 0x1c58b0;
dmg4 = BASE + 0x1c4340; dmh4 = BASE + 0x1c6800;
dmg5 = BASE + 0x1c7860; dmh5 = BASE + 0x1c8000;
dmg6 = BASE + 0x1c8750; dmh6 = BASE + 0x1c9c40;   /* basic debug info (game section, zoom camera) */
dmg7 = BASE + 0x1cafa0; dmh7 = BASE + 0x1cba30;   /* battle debug (area / encounter / never die) */
dmg8 = BASE + 0x1cc470; dmh8 = BASE + 0x1ccd60;   /* battle character parameters */
dmg9 = BASE + 0x1cd770; dmh9 = BASE + 0x1ce160;   /* game parameters (full items, gil, ...) */
texanim_step    = BASE + 0x253f30;     /* 5b TEXANIM-001: texture anim stepper (id, a+8, a+0x910), call 0x32cbe7 */
game_ppp_pause  = BASE + 0x189ea1c8;   /* 5b MAG-006/029: particle pause flag (PC DAT_0230fd34), read in Ppp_ProgramStep at 0x1fa725 */
ppp_step_cont   = BASE + 0x1fa636;     /* Ppp_ProgramStep 0x1fa630 after its first 6 bytes (entry jmp -> ppp_hook) */
ppp_ret_unit    = BASE + 0x2f451e;     /* return address of the effect-unit call 0x2f4519 (PC FUN_008008b0) */
game_frame_ctr  = BASE + 0x18c2d170;   /* 5b MAG-009: global frame counter (every pass), PC g_frame_counter */
game_vb2        = BASE + 0x132730c;    /* CLK-002: counter +2 per pass (map anim getter 0x43e6b0) */
game_fc_ret     = BASE + 0x1327410;   /* return value of the stock counter getter 0x342950 */
mc_counter      = BASE + 0x18f59ffc;   /* g + 0x3fc: our tick-rate counter (service table +0x17e0 points here) */
fx_skip         = BASE + 0x18f59ff8;   /* g + 0x3f8: FX-010 spawn skip byte (src/fieldfx.c) */
fx_step         = BASE + 0x1fa7a0;     /* 5b FX-010: field particle step (PC FUN_007122f0), only caller 0x1eb37d */
fx_spawn_back   = BASE + 0x1fa816;     /* its spawn loop guard jle (after the 6 bytes fx_spawn replays) */
fx_spawn_done   = BASE + 0x1fa87c;     /* after the spawn loop */
fx_rs_back      = BASE + 0x1fad20;     /* loop restart (inlined, 0x1fad19): after the 7 bytes fx_rs replays */
fx_rs_skip      = BASE + 0x1fad87;     /* after the restart: next particle */
game_ppp_cur    = BASE + 0x189ea2d0;   /* current particle program (set by both step functions on entry) */
game_dec        = BASE + 0x17d8c0;     /* handle id -> object pointer (particle defs, ops) */
fx_op1_draw     = BASE + 0x214f2e;     /* shape op 0x214950 (PC 0x747540): draw part */
fx_op1_integ    = BASE + 0x21581f;     /* integrate part, after its first instruction (7 bytes at 0x215818) */
fx_op1_end      = BASE + 0x2159a0;     /* epilogue (the stock pause gate's target) */
fx_op2_draw     = BASE + 0x21614c;     /* shape op 0x215b60 (PC 0x748790) */
fx_op2_integ    = BASE + 0x216a70;     /* after 0x216a69 (7 bytes) */
fx_op2_end      = BASE + 0x216bf0;
game_opu_walk   = BASE + 0x305fb0;     /* 5b MAG-025: OPU walker (ctx, pass), PC OpuMain_UnitBytecodeWalk */
game_opu_find   = BASE + 0x306e50;     /* unit lookup (ctx+0x310, obj, id), PC FUN_00801060 */
game_res_find   = BASE + 0x2f2fa0;     /* effect file resource (file, type, id); type 4 pure -> game_dec */
m25_s_back      = BASE + 0x3062f6;     /* stream entry, after movsx rdx,cx; mov rsi,[rbp-0x30] */
m25_next_site   = BASE + 0x306440;     /* next stream (patched: m25_n) */
m25_d_skip      = BASE + 0x3063a8;     /* WAIT > 0: mov rbx,rax; jmp next stream (count kept) */
m25_d_back      = BASE + 0x3063a4;     /* after lea rdx,[rdx+rsi+0x10]: dec cl; store */
m25_optab       = BASE + 0xa421b0;     /* EXE handler table */
m25_h1_back     = BASE + 0x30634d;
m25_h2_back     = BASE + 0x306377;
m25_h_after     = BASE + 0x30638f;     /* mov rbx,rax; yield test */
m25_n_back      = BASE + 0x306448;
m25_g_back      = BASE + 0x3064e3;
m25_ftab        = BASE + 0xa429b0;     /* follow handler table (12) */
m25_f_back      = BASE + 0x30671a;     /* after the follow call */
pad_latch       = BASE + 0x39e110;     /* UI-017: pad latch (press edges), PC FUN_008893e0 */
/* test cheats (extras.c, build.py --extras --cheats) */
chr_learn_all   = BASE + 0x294ca0;     /* debug "full": all 18 records learn every ability (ply_data masks) */
btl_rand        = BASE + 0x2a00b0;     /* Btl_Rand(stream): seeds 0x12cad40 */
chr_join        = BASE + 0x294a50;     /* debug (id, on): record +0x28 flag 0x11, party list +0x3d58 for id <= 7 */
game_btl_chrs   = BASE + 0x12c90e8;    /* pointer to the battle character table, stride 0xfc0 (no haste cheat) */
game_save       = BASE + 0x18a08f80;   /* save block; character records +0x55d0 stride 0x94 (18) */
fld_jump_unlock = BASE + 0x386710;     /* [0x134c430] |= 0x80, +0x240 |= 2: lets map_jump run outside events (AutoTest JumpMap) */
map_jump        = BASE + 0x372ad0;     /* (room, entrance, mode): field map jump; 0x3a17d0 writes save +0 room / +0xc entrance */
game_maplist    = BASE + 0x18f1a290;   /* map list pointer: entries 0x10 (name, id u32 at +0xc) */
game_maplist_n  = BASE + 0x139e014;    /* map list count */
game_jump_pend  = BASE + 0x1363169;    /* 1 after a map jump request */
game_sync_mode  = BASE + 0x13273b8;    /* CLK-013: SyncData timeline active (PC DAT_012fb8a0); fetch 0x165040 */
mm_got          = BASE + 0xa6df38;     /* magmods.c: GOT slot of the module start stub 0x7c8860 */
mm_stub         = BASE + 0x7c8860;
mf_unload       = BASE + 0x5a4460;     /* mag018.c: MagicFile Unload (module unloaded inside) */
game_magic_id   = BASE + 0xa05df0;
game_mesh_ntex  = BASE + 0x189fca00;  /* meshfix.c: texture count for the next particle mesh create */
mesh_new        = BASE + 0x24bf60;     /* meshfix.c: particle mesh create (key, mode) */
sv_read1        = BASE + 0x176740;     /* saveswap.c: save file read (path, buf, size) */
sv_read2        = BASE + 0x176860;     /* saveswap.c: save file read into buffer */
/* MAG-030 (src/mag030.c): OPP walk 0x2f5390, handler table 0xa42110 (relocated) */
m30_op1_fn      = BASE + 0x309910;
m30_op9_fn      = BASE + 0x30b360;
m30_op10_fn     = BASE + 0x309cc0;
m30_op17_fn     = BASE + 0x30a300;
menu_open       = BASE + 0x3ab550;     /* src/lab.c: open the battle command window (id) */
btl_submit      = BASE + 0x28e510;     /* submit a command cue (PC FUN_00792d60) */
m25_trail_fn    = BASE + 0x61ddb0;     /* src/mag025.c: PRX-table trail op */
game_opu_ctx    = BASE + 0x1312ca0;    /* src/mag025.c: unit contexts */
m32_del_back    = BASE + 0x306b06;
w2s_run         = BASE + 0x6270a0;     /* src/pcrows.c: 2D animation set step + draw (PC 0xA7B460) */
game_ui2d_res   = BASE + 0x1c52eb0;
famx_record_draw = BASE + 0x460d30;    /* family-X record draw callback (PC FUN_00930060) */
ppp_ret_famx    = BASE + 0x461efd;     /* return address of its Ppp_ProgramStep call 0x461ef8 */
game_enc        = BASE + 0x17d920;
fx_part_free    = BASE + 0x1ecb00;
pcr_fd_back     = BASE + 0x1fadaf;
pcr_fd_alive    = BASE + 0x1fadbe;
pcr_key_add     = BASE + 0x22c501;
pcr_key_skip    = BASE + 0x22c557;
m20_walk_fn     = BASE + 0x4628e0;     /* MAG-020 (src/mag020.c): family-X node walk, call 0x45fe63 in 0x45fde0 */
/* 5c UI rows (src/ui.c, build.py --ui) */
m27_exec_fn     = BASE + 0x33d4f0;     /* exec count getter, magic service table +0x7e8 (MAG-027 gates) */
blur_alpha_fn   = BASE + 0x19b450;     /* UI-BLUR: MotionBlur set strength (object, xmm0), call 0x140537 */
blur_copy_fn    = BASE + 0x159a90;     /* full-screen texture copy / blend, last call of the blur draw 0x1862e3 */
ui_fade_fn      = BASE + 0x341730;    /* UI-001 Sg_ScreenFadeUpdate (PC 0x8214EA call target), call 0x345ada */
ui_fade_state   = BASE + 0x1326630;    /* outputs 0x..30-3f, slots 0x1326640 x5 (0x10), mask 0x1326690 */
ui_fade_type    = BASE + 0x9f8274;     /* fade type output (-1 = none), PC 0x00C496D0 */
ui_grid_fn      = BASE + 0x445810;     /* UI-013 distortion grid (scene, n), PC FUN_00913200; call 0x43c48a */
ui_mm_fn        = BASE + 0x4553d0;     /* UI-014 minimap draw (obj, mode), PC 0x91DA80; pulse obj+0x88 */
ui_water_fn     = BASE + 0x14e650;     /* UI-021 title water flipbook, PC FUN_0065b5b0; tail jump 0x1181ca */
ui_water_frame  = BASE + 0xe6f8d1;     /* frame (wraps 0x46), +1 counter */
ui_fury_fn      = BASE + 0x161cb0;     /* UI-022 Fury stick poll, PC FUN_00630de0; runner call 0x345f02 */
ui_fury_armed   = BASE + 0x1363220;    /* PC DAT_0133c930 */
ui_sph_fn       = BASE + 0x5f7600;     /* UI-SPH-001 Sphere Grid update, PC FUN_00a53570; task tail jump 0x40b560 */
ui_names_show   = BASE + 0x3a8d61;     /* UI-NAMES battle party window: show the current status name */
ui_names_back   = BASE + 0x3a9303;     /* ... count its 20 passes down (after the 5 bytes ui_names replays) */
ui_scroll_draw  = BASE + 0x41265b;     /* UI-SCROLL wide text in the battle lists: draw at the current offset */
ui_scroll_back  = BASE + 0x412322;     /* ... wait / slide step (after the lea ui_scroll replays) */
ui_sheet_fn     = BASE + 0x1853b0;     /* UI-BLUR3 sheet effect draw (keeps the last picture) */
ui_msg_fn       = BASE + 0x3aa630;     /* UI-MSG battle message line (slides when too wide) */
ui_msg_x        = BASE + 0x1365130;    /* ... its x offset */
ui_count_fn     = BASE + 0x28a420;     /* UI-COUNT countdown numbers over the characters */
ui_chars        = BASE + 0x12c90e8;    /* ... pointer to the battle characters */
ui_scroll_mode  = BASE + 0x139d2e0;    /* step state per list: 0 wait, 1 slide, 2 wait at the end */
ui_grid_ptr     = BASE + 0x18f23e00;   /* Sphere Grid state, PC DAT_02305834; hand bob +0x18f88/+0x18f8c */
ppp_ret_sphere  = BASE + 0x603192;     /* UI-SPH-002 return of the Sphere Grid Ppp_ProgramStep call 0x60318d */
exe_lo          = BASE;
exe_hi          = BASE + 0x9e4000;     /* end of the R-X text segment page */
g               = BASE + 0x18f59c00;   /* slack after the data segment (ends 0x18f59bb0), up to 0x400 bytes */

CAVE_START = BASE + 0x9dd200;          /* padding after .eh_frame_hdr (table ends 0x9dd14c) */
CFG_START  = BASE + 0x9e39f0;          /* config bytes at the very end (0x9e3900 -> 0x9e3a00 in test 8, -0x10 for cfg_stock30) */
CAVE_END   = BASE + 0x9e3a34;          /* end of the R-X text segment */
CAVE2_START = BASE + 0x62ffa0;         /* dead Gnm command-buffer code: no xrefs, relocs or exports (tools/an_cave2.py) */
CAVE2_END   = BASE + 0x63c760;         /* leaf functions from 0x63c800 are live */

CAVE3_START = BASE + 0x38cfa0;         /* 11 dead game functions: no xrefs, relocs or raw pointers (tools/an_cave2.py, 2026-12-24) */
CAVE3_END   = BASE + 0x38f690;

CAVE4_START = BASE + 0xe6720;          /* one dead 9.4 KB game function (tools/an_cave2.py, 2026-12-24) */
CAVE4_END   = BASE + 0xe8bf0;

/* src/story.c: player options in the Config menu, Story Mode */
game_save_b     = BASE + 0x18a08f80;
game_btl_b      = BASE + 0x18a10680;
game_reward     = BASE + 0x18a12a50;   /* battle rewards: +0x80 AP x18, +0xcc gil, +0xd0 items, +0xd2 equipment */
game_cfgrows    = BASE + 0x13668e8;    /* Config menu: list of row pointers */
cm_text_fn      = BASE + 0x3cf510;     /* menu text (id) */
cm_help_fn      = BASE + 0x3cf720;     /* its help line (id) */
sm_grid_fn      = BASE + 0x5fcb70;     /* set up the chosen sphere grid (New Game), call 0x36fb58 */
sm_msg_fn       = BASE + 0x373340;     /* text of a message of the running event (id) */
sm_close_fn     = BASE + 0x3731b0;     /* close a message window */
sm_win_fn       = BASE + 0x373210;     /* message window struct (window) */
sm_save_fn      = BASE + 0x296350;     /* save block getter */
/* src/god.c: invincible party, video skip */
g2              = BASE + 0x18f59bc0;   /* 0x40 bytes between the end of the data segment and g */
mv_playing      = BASE + 0x5b16e0;     /* video player still running? call 0x19d852 */
hp_change       = BASE + 0x271a80;     /* HP down by n (poison 0x29b306, Regen on a zombie 0x29acd8) */
od_gauge        = BASE + 0x282f00;     /* Overdrive gauge for a hit, call 0x26fb71 */
sm_loot_fn      = BASE + 0x281a50;     /* rewards of one defeated monster, call 0x2706f8 */

SECTIONS {
    . = CAVE4_START;
    .cave4  : { *(.cave4) *(.cave4.ro) }
    cave4_end = .;
    . = CAVE3_START;
    .cave3  : { *(.cave3) *(.cave3.ro) }
    cave3_end = .;
    . = CAVE2_START;
    .cave2  : { *(.cave2) *(.cave2.ro) }
    cave2_end = .;
    . = CAVE_START;
    .text   : { *(.text.entry) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    code_end = .;
    . = CFG_START;
    .cfg    : { KEEP(*(.cfg)) }
    cfg_end = .;
    .data   : { *(.data .data.*) }
    .bss    : { *(.bss .bss.*) *(COMMON) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.debug*) }
}
ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0, "runtime must not use writable sections: keep state in g")
ASSERT(code_end <= CFG_START, "runtime code overflows into the config block")
ASSERT(cave2_end <= CAVE2_END, "runtime code overflows the second cave")
ASSERT(cave3_end <= CAVE3_END, "runtime code overflows the third cave")
ASSERT(cave4_end <= CAVE4_END, "runtime code overflows the fourth cave")
ASSERT(cfg_end <= CAVE_END, "config block past the end of the text segment")
