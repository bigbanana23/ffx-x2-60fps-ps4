/* Links the FFX-2 runtime at its runtime address (game loads at 0x400000, ASLR off). Imports: build/x2/imports.ld.
   Every address: analysis/x2/PLAN_X2.md. Lines must keep the form "name = BASE + 0x...;" (tools/x2 parses them). */
BASE = 0x400000;
INCLUDE imports.ld

Sg_MainLoop     = BASE + 0x338f10;     /* (float dt) */
game_flip_rate  = BASE + 0xc462a0;     /* n-1 stored by SetFlipInterval 0xfb5d0 */
game_backlog    = BASE + 0xef804c;
game_exec       = BASE + 0xb9820d;     /* byte, Sg_SetExecFrames 0x400920 */
game_video      = BASE + 0xc46a48;     /* pointer; +0x754 VideoOut handle */
game_map        = BASE + 0xb9a6c0;
game_magic_id   = BASE + 0xb9bf34;     /* getter 0x5a6180 */
game_magic_on   = BASE + 0xb9bf38;
game_menu_up    = BASE + 0x1291624;
game_menu_up2   = BASE + 0x1291628;
game_menu_req   = BASE + 0xef8524;
game_sync_mode  = BASE + 0xef80e8;

/* camera (x2cam.c) */
cam_finalize    = BASE + 0x351d30;
cam_commit      = BASE + 0x10b5a0;
cam_set_fov     = BASE + 0x10baf0;
cam_set_aspect  = BASE + 0x10bb30;
game_view       = BASE + 0x1844cb80;
game_cam_lookat = BASE + 0x1844cbcc;
game_cam_map    = BASE + 0x1844cbd4;
game_cam_debug  = BASE + 0x1844d168;
game_cam_blocks = BASE + 0x1844cbe0;
game_hd         = BASE + 0xed7460;     /* pointer; slot mask at +0x2e0 (0x155140) */
/* characters (x2act.c) */
act_drawmain    = BASE + 0x3f1350;
game_actors     = BASE + 0x18707078;
game_actor_count = BASE + 0x1870b600;
/* speed fixes (x2fix.c) */
run_tasks       = BASE + 0x381e70;     /* all draw tasks */
mag_dispatch    = BASE + 0x307910;
fade_update     = BASE + 0x405df0;
pad_latch       = BASE + 0x465e40;
game_seed9      = BASE + 0xef8564;     /* Btl_Rand 0x33b040 seeds 0xef8540, stream 9 */
game_cam_ease   = BASE + 0xef8485;
game_draw_ctr_a = BASE + 0x1844e1c0;
game_draw_ctr_b = BASE + 0x184623e4;
game_frame_ctr  = BASE + 0x183da9e0;
game_fade       = BASE + 0x1247b70;
game_fade_type  = BASE + 0xb98244;
game_svc        = BASE + 0xbece68;     /* magic service table: MagicFile_Start 0x5a6020, call 0x5a60ab */
game_fc_getter  = BASE + 0x337670;
game_fc_ret     = BASE + 0xef8150;
game_tex0       = BASE + 0x2cb8a0;
/* limbs, cloth, character textures (x2limb.c) */
lim_step        = BASE + 0x3e69a0;
lim_seq         = BASE + 0x3fbfa0;
lim_motev       = BASE + 0x3eab60;
lim_noskel      = BASE + 0x3ed880;
lim_sync        = BASE + 0x727540;
lim_job         = BASE + 0x3ec360;     /* (first actor, int* mode, int* count) */
texanim_step    = BASE + 0x207760;
cloth_attach    = BASE + 0x3e8f60;     /* cloth job 0x3f1220 */
cloth_sim       = BASE + 0x3f7c80;
cloth_deform    = BASE + 0x3f09e0;
chr_add         = BASE + 0x108630;     /* (model) -> 0x1599e0(game_hd, model) */
rot_x           = BASE + 0x188330;     /* skeleton job bone loop 0x3e9a68 */
rot_y           = BASE + 0x1882a0;
rot_z           = BASE + 0x188210;
game_half       = BASE + 0x1241c94;    /* setter 0x3e6980 */
game_freeze     = BASE + 0xef8490;     /* getter 0x337c80 */
game_op116      = BASE + 0x5af7b0;
game_op116_slot = BASE + 0xbef210;     /* op table 0xbef160 (service slot PC +0xc24), entry 0x16 */
/* map clocks, minimap, Garment Grid (x2ui.c) */
game_vb2        = BASE + 0xef8044;     /* += 2 at 0x33abbe */
minimap_draw    = BASE + 0x5047b0;     /* (object, mode) */
game_minimap    = BASE + 0x12d39a0;
ky_walk         = BASE + 0x2d3060;
ky_draw         = BASE + 0x2d9ba0;
ky_clock        = BASE + 0xef32c0;
ky_windows      = BASE + 0xef32c8;
ky_block        = BASE + 0xef4044;
ky_pulse        = BASE + 0xb4d940;
ky_phase        = BASE + 0xef3278;
/* blinking draws (x2blink.c) */
task_create     = BASE + 0x382490;     /* group 0x60; script command 0x3b1dd0 (PC FUN_00695240) */
hd_models_first = BASE + 0x1163d0;     /* service slot PC +0xebc */
/* particles (x2ppp.c) */
shat_once       = BASE + 0x115120;     /* battle-start shatter (x2opt.c) */
shat_flag       = BASE + 0x308330;
/* small speed fixes (x2hold.c) */
task_create0    = BASE + 0x382350;     /* the other task groups, same arguments */
task_create1    = BASE + 0x3823b0;
task_create2    = BASE + 0x382420;
hold_now        = BASE + 0x1887bf50;   /* in the slack behind gp */
vec_add         = BASE + 0x1884f0;
blur_set        = BASE + 0x1b7ea0;
sheet_draw      = BASE + 0x19b830;
blur_draw       = BASE + 0x19c770;
pic_copy        = BASE + 0x1638d0;
camh_k          = BASE + 0x997dd8;     /* 0.9 */
sheet_skip      = BASE + 0x4f3852;
sheet_go        = BASE + 0x4f380a;
ppp_pause       = BASE + 0x1467850;
game_fx_rng     = BASE + 0xb34080;     /* random generator of all effects, user 0x383610 + ~50 ops */
game_fx_rng_on  = BASE + 0xc10994;
ppp_step        = BASE + 0x5445a0;     /* Ppp_ProgramStep (PC 0x7FED00), service slot PC +0xb00 */
ppp_field_step  = BASE + 0x5456c0;     /* PC 0x7FEF20, only caller 0x532593 */
ppp_override    = BASE + 0x3c9360;     /* PC FUN_006ba090 */
game_dec        = BASE + 0x18e750;     /* 32-bit handle -> pointer */
rst_next1       = BASE + 0x545036;     /* after the inlined restart, in the two steps */
rst_next2       = BASE + 0x545d96;
dsc_loop        = BASE + 0x5881d6;     /* pppDrawShapeCamera 0x5873a0: sub-particle loop / end */
dsc_end         = BASE + 0x588310;
dsd_draw        = BASE + 0x588a66;     /* pppDrawShapeCameraDisPos 0x588490: draw / loop / end */
dsd_loop        = BASE + 0x5891b1;
dsd_end         = BASE + 0x5892f0;
t3_end          = BASE + 0x55a449;     /* pppKeShpTail3 0x55a3b0 */
/* effect nodes (x2famx.c) */
famx_walk       = BASE + 0x513e10;
famx_record_draw = BASE + 0x512310;
ppp_stop_status = BASE + 0x533c00;

/* effect scripts (x2opu.c): places inside the walker 0x3be810 */
opu_walk        = BASE + 0x3be810;     /* (context, pass), service slot PC +0xb14 */
opu_find        = BASE + 0x3bfb00;
opu_h_back      = BASE + 0x3bec74;
opu_after       = BASE + 0x3bee0a;     /* after the stream loop */
opu_s_back      = BASE + 0x3becd0;
opu_skip        = BASE + 0x3bed62;     /* on to the next stream, nothing changed */
opu_d_back      = BASE + 0x3bed5e;
opu_h1_back     = BASE + 0x3bed03;
opu_h2_back     = BASE + 0x3bed27;
opu_after_op    = BASE + 0x3bed4b;     /* rax = new script PC; yield test */
opu_n_back      = BASE + 0x3bedf7;
opu_g_back      = BASE + 0x3bee3f;
opu_f_back      = BASE + 0x3befa5;
opu_next_unit   = BASE + 0x3beb20;
opu_ftab        = BASE + 0xbd12b0;

/* missed first step of new effect objects (x2stamp.c) */
mm_got          = BASE + 0xc0b350;
game_magic_started = BASE + 0x1467da8;

/* zero-part mesh crash (x2mesh.c) */
mesh_new        = BASE + 0x5a55b0;
mesh_nparts     = BASE + 0x18741b60;

/* test helper (x2rc.c, builds --testNrc only) */
sv_dialog_load  = BASE + 0x1874b0;     /* (size, buffer): save list for loading (dialog mode 3); the title's Load 0x17eec0 ends there. NOT 0x187660: settings read at boot */
sv_check        = BASE + 0x16c760;
sv_done         = BASE + 0x16cd10;
magic_set_id    = BASE + 0x5a6140;
map_jump        = BASE + 0x436460;     /* (room, entrance, mode) */
game_atel       = BASE + 0x126b3a0;
game_saveblk    = BASE + 0x1aa67b0;    /* getter 0x3299e0 */
game_btl        = BASE + 0x183dc870;
game_btl_req    = BASE + 0x183de2e0;   /* game_btl + 0x1a70 */
game_btl_enc    = BASE + 0x183dd90c;   /* game_btl + 0x109c */
bsel_area       = BASE + 0xb4e144;
bsel_flat       = BASE + 0xef8d0c;
bsel_group      = BASE + 0xef8cc0;
bsel_form       = BASE + 0xef8cc4;
bsel_name       = BASE + 0x356680;     /* (mode, out) */

/* options (x2opt.c) */
game_cfgword    = BASE + 0x1aadf80;    /* save block + 0x77d0: the Config choices; bits 24..26 are ours */
game_new        = BASE + 0x8f9b30;     /* operator new, used by the memory overlay 0x18c730 */
game_cfgcount   = BASE + 0x129388c;    /* Config page: number of rows (byte), set at 0x493fc0 */
game_cfgrows    = BASE + 0x1293880;    /* Config page: list of row pointers */
cfg_text        = BASE + 0x314830;     /* (bank, id, x): menu text */
cfg_help        = BASE + 0x3148d0;     /* the same: help line */
enc_roll        = BASE + 0x2edd40;     /* (map, zone, distance): random battle roll, only caller 0x440624 */
mv_playing      = BASE + 0x6f01a0;     /* (video player): sceAvPlayerIsActive */
hit_first       = BASE + 0x2fd5d0;     /* (target): first call inside the hit function 0x2f9c80 */
btl_reward      = BASE + 0x310df0;     /* (killer, killer record, monster id, monster, rewards 0x183de5c8) */
txt_ctor        = BASE + 0x1679f0;     /* debug text object, FFX 0x15ffd0 and so on: identical code */
txt_load        = BASE + 0x167ee0;
txt_set         = BASE + 0x1687a0;
txt_pos         = BASE + 0x1680a0;
txt_layout      = BASE + 0x168980;
txt_vis         = BASE + 0x168080;
txt_draw        = BASE + 0x168820;
md_draw         = BASE + 0x18cd70;     /* memory overlay draw, only caller 0x141055 */
run_reset0      = BASE + 0x10bfb0;     /* what the runner 0x33ada0 does before each pass */
run_reset1      = BASE + 0x10e790;
run_reset2      = BASE + 0x564fe0;
run_reset3      = BASE + 0x113ce0;

gp              = BASE + 0x1887bf40;   /* slack after bss (ends 0x1887bf38) up to the 16 KB page end 0x1887c000 */
gp_magic        = BASE + 0x1887bf48;

CAVE_START  = BASE + 0xb2c2c0;         /* zero padding after .eh_frame_hdr (table ends 0xb2c2bc) */
CFG_START   = BASE + 0xb33160;
CAVE_END    = BASE + 0xb3319c;         /* end of the R-X text segment's file data */
CAVE2_START = BASE + 0x75c4f0;         /* dead Gnm command-buffer code (tools/x2/caves.py check 75c4f0 768cb0) */
CAVE2_END   = BASE + 0x768cb0;

SECTIONS {
    . = CAVE2_START;
    .cave2  : { *(.cave2) }
    .cave2ro : { *(.cave2.ro) }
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
ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0, "runtime must not use writable sections")
ASSERT(code_end <= CFG_START, "runtime code overflows into the config block")
ASSERT(cave2_end <= CAVE2_END, "runtime code overflows the second cave")
ASSERT(cfg_end <= CAVE_END, "config block past the end of the text segment")
