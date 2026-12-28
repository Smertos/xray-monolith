#pragma once
// Macros that a module cannot export. Generated from the headers that define them.
#define XRAPI_API 
#define NET_DUMP_COMPRESSION 0
#define NET_TAG_NONCOMPRESSED 0xC0
#define NET_USE_COMPRESSION 1
#define NET_LOG_COMPRESSION 0
#define NET_USE_COMPRESSION_CRC 1
#define NET_TAG_COMPRESSED 0xC1
#define NET_USE_LZO_COMPRESSION 1
#define ASP_PSI_ATTACK (1 << 12)
#define FUNCTION_CAST(T,ptr) reinterpret_cast<T>(ptr)
#define AC_CHK(expr) { expr; }
#define luabind_class_online_offline_group2(a,b,c,d) DEFINE_LUABIND_CLASS_WRAPPER_2(a,CWrapperAbstractOnlineOfflineGroup<a>,b,c,d) luabind_virtual_OnlineOfflineGroup(a,CWrapperAbstractOnlineOfflineGroup<a>)
#define luabind_virtual_OnlineOfflineGroup(a,b) luabind_virtual_DynamicAlife(a,b) luabind_virtual_online_offline_group(a,b)
#define luabind_virtual_online_offline_group(a,b) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,update) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,get_current_task)
#define DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,c) .def(#c, &a::c, &b::c##_static)
#define luabind_virtual_DynamicAlife(a,b) luabind_virtual_Alife(a,b) luabind_virtual_dynamic_alife(a,b)
#define luabind_virtual_dynamic_alife(a,b) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,on_spawn ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,on_before_register ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,on_register ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,on_unregister ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,keep_saved_data_anyway) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,switch_online ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,switch_offline )
#define luabind_virtual_Alife(a,b) luabind_virtual_Abstract(a,b) luabind_virtual_alife(a,b)
#define luabind_virtual_alife(a,b) DEFINE_LUABIND_VIRTUAL_FUNCTION_EXPLICIT_CONST_0(a,b,can_switch_online,bool) DEFINE_LUABIND_VIRTUAL_FUNCTION_EXPLICIT_CONST_0(a,b,can_switch_offline,bool) DEFINE_LUABIND_VIRTUAL_FUNCTION_EXPLICIT_CONST_0(a,b,interactive,bool) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,used_ai_locations ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,can_save )
#define DEFINE_LUABIND_VIRTUAL_FUNCTION_EXPLICIT_CONST_0(a,b,c,d) .def(#c, (d (a::*)() const)(&a::c), (d (*)(const a*))(&b::c##_static))
#define luabind_virtual_Abstract(a,b) luabind_virtual_Pure(a,b) luabind_virtual_abstract(a,b)
#define luabind_virtual_abstract(a,b) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,STATE_Write ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,STATE_Read ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,init )
#define luabind_virtual_Pure(a,b) luabind_virtual_pure(a,b)
#define luabind_virtual_pure(a,b) .def( constructor<LPCSTR>())
#define DEFINE_LUABIND_CLASS_WRAPPER_2(type,wrapper,name,base1,base2) luabind::class_<type, bases<base1, base2>, wrapper>(name)
#define luabind_class_creature3(a,b,c,d,e) DEFINE_LUABIND_CLASS_WRAPPER_3(a,CWrapperAbstractCreature<a>,b,c,d,e) luabind_virtual_Creature(a,CWrapperAbstractCreature<a>)
#define luabind_virtual_Creature(a,b) luabind_virtual_DynamicAlife(a,b) luabind_virtual_creature(a,b)
#define luabind_virtual_creature(a,b) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,g_team ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,g_squad ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,g_group ) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,on_death)
#define DEFINE_LUABIND_CLASS_WRAPPER_3(type,wrapper,name,base1,base2,base3) luabind::class_<type, bases<base1, base2, base3>, wrapper>(name)
#define NO_MONSTER_COMMUNITY_INDEX MONSTER_COMMUNITY_INDEX(-1)
#define POSTPROCESS_FILE_EXTENSION ".ppe"
#define POSTPROCESS_FILE_VERSION 0x0002
#define POSTPROCESS_PARAMS_COUNT 11
#define STAT_TEAM_COUNT 3
#define GAMEMTL_FILENAME "gamemtl.xr"
#define GAMEMTL_CHUNK_FLAGS 0x1001
#define GAMEMTLS_CHUNK_MTLS 0x1002
#define GAMEMTL_CHUNK_FLOTATION 0x1004
#define GAMEMTL_CHUNK_MAIN 0x1000
#define GAMEMTLS_CHUNK_AUTOINC 0x1001
#define GAMEMTL_CHUNK_DESC 0x1005
#define GAMEMTLS_CHUNK_MTLS_PAIR 0x1003
#define GAMEMTL_NONE_ID u32(-1)
#define GAMEMTL_CHUNK_FACTORS_MP 0x1008
#define GAMEMTL_CHUNK_FACTORS 0x1003
#define GAMEMTLS_CHUNK_VERSION 0x1000
#define GAMEMTL_CHUNK_PHYSICS 0x1002
#define GAMEMTL_CHUNK_INJURIOUS 0x1006
#define GAMEMTL_CHUNK_DENSITY 0x1007
#define GAMEMTL_CURRENT_VERSION 0x0001
#define GP_EMAIL_LEN 128
#define GP_PASSWORD_LEN 32
#define GP_NICK_LEN 32
#define LST_SRV_PROP 1
#define LST_COLUMN_COUNT 7
#define LST_SERVER 0
#define LST_PLAYERS 2
#define effExplodeHit (eStartEffectorID+4)
#define eStartEffectorID 50
#define MAX_BONE_PARAMS 4
#define AI_MAX_EVALUATION_FUNCTION_COUNT 128
#define eCEVampire ((ECamEffectorType)(cefNext+13))
#define GAMEMTLPAIR_CHUNK_BREAKING 0x1002
#define GAMEMTLPAIR_CHUNK_STEP 0x1003
#define GAMEMTLPAIR_CHUNK_COLLIDE 0x1005
#define GAMEMTLPAIR_CHUNK_PAIR 0x1000
#define GAMEMTL_SUBITEM_COUNT 20
#define SUCCEEDED(result) ((result) >= 0)
#define E_FAIL static_cast<HRESULT>(0x80004005L)
#define OBJECT_CHUNK_DATA 0x0002
#define SMALL_OBJECT_RADIUS 0.6f
#define HUD_CURSOR_SECTION "hud_cursor"
#define DESIRED_DIR 1
#define ENGINE_LUA_ALIFE_STORAGE_MANAGER_CALLBACKS 
#define SAMPLE_SIZE 256
#define DETAIL_VERSION_4 4
#define DETAIL_VERSION_3 3
#define effAlcohol (eStartEffectorID+2)
#define effActorDeath (eStartEffectorID+10)
#define effPsyHealth (eStartEffectorID+6)
#define _strtoui64 strtoull
#define FAKE_DEATH_TYPES_COUNT 4
#define p_image_count 6
#define BEH_REPEAT 2
#define BEH_RESET 0
#define SHAPE_HERM 1
#define SHAPE_LINE 3
#define SHAPE_BEZI 2
#define BEH_OSCILLATE 3
#define BEH_OFFSET 4
#define SHAPE_STEP 4
#define BEH_LINEAR 5
#define B_VERT MK_CLSID('V',' ',' ',' ',' ',' ',' ',' ')
#define MK_CLSID(a,b,c,d,e,f,g,h) CLASS_ID((CLASS_ID(a)<<CLASS_ID(56))|(CLASS_ID(b)<<CLASS_ID(48))|(CLASS_ID(c)<<CLASS_ID(40))|(CLASS_ID(d)<<CLASS_ID(32))|(CLASS_ID(e)<<CLASS_ID(24))|(CLASS_ID(f)<<CLASS_ID(16))|(CLASS_ID(g)<<CLASS_ID(8))|(CLASS_ID(h)))
#define B_DEFAULT_AREF MK_CLSID('L','M','_','A','R','E','F',' ')
#define B_DEFAULT MK_CLSID('L','M',' ',' ',' ',' ',' ',' ')
#define B_DETAIL MK_CLSID('D','_','S','T','I','L','L',' ')
#define B_BmmD MK_CLSID('B','m','m','D','o','l','d',' ')
#define B_VERT_AREF MK_CLSID('V','_','A','R','E','F',' ',' ')
#define mtBullets (1<<5)
#define luabind_class_zone2(a,b,c,d) DEFINE_LUABIND_CLASS_WRAPPER_2(a,CWrapperAbstractZone<a>,b,c,d) luabind_virtual_Zone(a,CWrapperAbstractZone<a>)
#define luabind_virtual_Zone(a,b) luabind_virtual_DynamicAlife(a,b) luabind_virtual_zone(a,b)
#define luabind_virtual_zone(a,b) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,update) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,smart_touch) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,enabled) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,suitable) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,register_npc) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,unregister_npc) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,task) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,detect_probability)
#define luabind_class_item2(a,b,c,d) DEFINE_LUABIND_CLASS_WRAPPER_2(a,CWrapperAbstractItem<a>,b,c,d) luabind_virtual_Item(a,CWrapperAbstractItem<a>)
#define luabind_virtual_Item(a,b) luabind_virtual_DynamicAlife(a,b) luabind_virtual_item(a,b)
#define luabind_virtual_item(a,b) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,bfUseful)
#define ASP_DRAG_CORPSE (1 << 1)
#define ASP_BACK_ATTACK (1 << 7)
#define CPHYSICOBJECT_CHANGE 
#define eCEPseudoGigantStep ((ECamEffectorType)(cefNext+14))
#define DOT4(u,v) ((u)[0]*(v)[0]+(u)[1]*(v)[1]+(u)[2]*(v)[2]+(u)[3]*((v)[3]))
#define eCEHit ((ECamEffectorType)(cefNext+7))
#define eCEMonsterHit ((ECamEffectorType)(cefNext+15))
#define _new_buy_wnd 
#define effPoltergeistTeleDetectStartEffect 2048
#define SNDENV_FILENAME "sEnvironment.xr"
#define DEMOSTRING_MAX_SIZE 256
#define DEVICE_RESET_PRECACHE_FRAME_COUNT 10
#define DEFAULT_NEWS_SHOW_TIME 5000
#define MAX_UI_UPGRADE_CELLS 25
#define S_OK 0L
#define MB_OK 0u
#define APIENTRY 
#define WINAPI 
#define AXIS_Z (1 << 2)
#define _atoi64 atoll
#define CROW_RADIUS (30.f)
#define CROW_RADIUS2 (60.f)
#define luabind_class_dynamic_alife3(a,b,c,d,e) DEFINE_LUABIND_CLASS_WRAPPER_3(a,CWrapperAbstractDynamicALife<a>,b,c,d,e) luabind_virtual_DynamicAlife(a,CWrapperAbstractDynamicALife<a>)
#define luabind_class_abstract2(a,b,c,d) DEFINE_LUABIND_CLASS_WRAPPER_2(a,CWrapperAbstractSection<a>,b,c,d) luabind_virtual_Abstract(a,CWrapperAbstractSection<a>)
#define _tzset tzset
#define END "]"
#define INI_W(what_to_do) if(inistream){ inistream->what_to_do;}
#define INI_ASSERT(what_to_do) {if(inistream) R_ASSERT3(0,#what_to_do,"not implemented");}
#define R_ASSERT3(expr,e2,e3) do {static bool ignore_always = false; if (!ignore_always && !(expr)) ::Debug.fail(_TRE(#expr),_TRE(e2),_TRE(e3),DEBUG_INFO,ignore_always);} while(0)
#define DEBUG_INFO __FILE__,__LINE__,__FUNCTION__
#define _TRE(arg) arg
#define HUD_CROSSHAIR_DYNAMIC (1<<7)
#define _FINDDATA_T _finddata64i32_t
#define MIN_LEGS_COUNT 1
#define luabind_class_item1(a,b,c) DEFINE_LUABIND_CLASS_WRAPPER_1(a,CWrapperAbstractItem<a>,b,c) luabind_virtual_Item(a,CWrapperAbstractItem<a>)
#define DEFINE_LUABIND_CLASS_WRAPPER_1(type,wrapper,name,base1) luabind::class_<type, base1, wrapper>(name)
#define RESULT_HEIGHT 480
#define RESULT_WIDTH 640
#define A_CHK(expr) { expr; }
#define B_MODEL MK_CLSID('M','O','D','E','L',' ',' ',' ')
#define B_TREE MK_CLSID('D','_','T','R','E','E',' ',' ')
#define WAYOBJECT_VERSION 0x0013
#define WAYOBJECT_CHUNK_VERSION 0x0001
#define WAY_PATROLPATH_CHUNK WAY_BASE+wtPatrolPath
#define WAY_BASE 0x1000
#define WAYOBJECT_CHUNK_NAME 0x0005
#define DIALOG_UPGRADE 
#define BIND_FUNCTION02(Z,A,B,C,F,G,I,J) DECLARE_FUNCTION12 (A,void,F,G) CAST_OBJECT0 (Z,A,B) CALL_FUNCTION02 (C,I,J)
#define CALL_FUNCTION02(C,F,G) l_tpEntity->C((F)(f),(G)(g)); }
#define CAST_OBJECT0(Z,A,B) CAST_OBJECT(Z,A,B) return; }
#define CAST_OBJECT(Z,A,B) B *l_tpEntity = smart_cast<B*>(Z); if (!l_tpEntity) { ai().script_engine().script_log (ScriptStorage::eLuaMessageTypeError,"%s : cannot access class member %s!",#B,#A);
#define smart_cast fast_dynamic_cast
#define DECLARE_FUNCTION12(A,D,F,G) _DECLARE_FUNCTION12(A,D,F,G) {
#define _DECLARE_FUNCTION12(A,D,F,G) D A (F f, G g)
#define BIND_FUNCTION01(Z,A,B,C,F,I) DECLARE_FUNCTION11 (A,void,F) CAST_OBJECT0 (Z,A,B) CALL_FUNCTION01 (C,I)
#define CALL_FUNCTION01(C,F) l_tpEntity->C((F)(f)); }
#define DECLARE_FUNCTION11(A,D,F) _DECLARE_FUNCTION11(A,D,F) {
#define _DECLARE_FUNCTION11(A,D,F) D A (F f)
#define BIND_FUNCTION10(Z,A,B,C,D,E) DECLARE_FUNCTION10 (A,D) CAST_OBJECT1 (Z,A,B,D,E) CALL_FUNCTION10 (C,D)
#define CALL_FUNCTION10(C,D) return ((D)(l_tpEntity->C())); }
#define CAST_OBJECT1(Z,A,B,D,E) CAST_OBJECT(Z,A,B) return ((D)(E)); }
#define DECLARE_FUNCTION10(A,D) _DECLARE_FUNCTION10(A,D) {
#define _DECLARE_FUNCTION10(A,D) D A () const
#define bindings_count kLASTACTION
#define CMD2(cls,p1,p2) { static cls x##cls(p1,p2); Console->AddCommand(&x##cls);}
#define __min(left,right) std::min((left), (right))
#define BEH_CONSTANT 1
#define SHAPE_BEZ2 5
#define SHAPE_TCB 0
#define flt_eps type_epsilon(float)
#define type_epsilon(T) (std::numeric_limits<T>::epsilon())
#define MAX_TERMS 2
#define VOTE_LENGTH_TIME 1
#define VOTE_QUOTA 0.51f
#define cpvector(u,v) CopyMemory(u,v,sizeof(float)*3)
#define CopyMemory(destination,source,size) std::memcpy((destination), (source), (size))
#define R_CHK(expr) do {static bool ignore_always = false; HRESULT hr = expr; if (!ignore_always && FAILED(hr)) ::Debug.error(hr,_TRE(#expr),DEBUG_INFO,ignore_always);} while(0)
#define FAILED(result) ((result) < 0)
#define MAX_HEAD_TURN_ANGLE (1.f*PI_DIV_4)
#define _CPU_FEATURE_MWAIT 0x0100
#define LUABIND_NO_ERROR_CHECKING 
#define REGISTRY_CHUNK_DATA 0x0009
#define WAIT_FAILED 0xffffffffu
#define WAIT_ABANDONED 0x00000080u
#define WAIT_OBJECT_0 0u
#define SPRING(cfm,erp) SPRING_S(cfm,erp,fixed_step)
#define SPRING_S(cfm,erp,s) ((erp)/(cfm)/s)
#define NEUTAL_REPUTATION 0
#define ASP_ROTATION_JUMP (1 << 8)
#define SECTION_HEADER "location_"
#define _total_anim_slots_ 13
#define PDA_TASK_XML "pda_tasks.xml"
#define _strupr strupr
#define DEL_INSTANCE(a) { Engine.External.pDestroy(a); a=NULL; }
#define mtObjectHandler (1<<2)
#define effCustomEffectorStartID 10000
#define MAX_PATH (PATH_MAX + 1)
#define MODULE_NAME "xrCore.dll"
#define DUMP_PHASE do {} while (0)
#define TIME_TO_RETURN 500
#define HUD_INFO (1<<3)
#define HUD_CROSSHAIR_DIST (1<<1)
#define FILE_ATTRIBUTE_NORMAL 0x00000080u
#define HUD_WEAPON (1<<2)
#define HUD_DRAW_RT (1<<10)
#define ACTOR_HEIGHT 1.75f
#define effFireHit (eStartEffectorID+3)
#define HUD_DRAW (1<<4)
#define WEAPON_MATERIAL_NAME "objects\\bullet"
#define D3DDECL_END() D3DVERTEXELEMENT9{0xff, 0, D3DDECLTYPE_UNUSED, 0, 0, 0}
#define E_NOTIMPL static_cast<HRESULT>(0x80004001u)
#define int_max type_max(int)
#define type_max(T) (std::numeric_limits<T>::max())
#define CNEW(type) new ( xr_alloc<type>(1) ) type
#define CDELETE(ptr) xr_delete(ptr)
#define MAX_BASKET 34
#define VERIFY_RMATRIX(M) 
#define VERIFY_BOUNDARIES2(pos,bounds,obj,msg) 
#define WRITE_QUERY_TO_LOG(S) 
#define effBigMonsterHit (eStartEffectorID+9)
#define TIME_TO_GO 2000
#define CAT_FREE 0xffff
#define FRUSTUM_SAFE (FRUSTUM_MAXPLANES*4)
#define FRUSTUM_MAXPLANES 12
#define FRUSTUM_P_NEAR (1<<4)
#define FRUSTUM_P_LEFT (1<<0)
#define FRUSTUM_P_RIGHT (1<<1)
#define FRUSTUM_P_BOTTOM (1<<3)
#define FRUSTUM_P_TOP (1<<2)
#define STM_SHOT_EFFECTOR 0x53564D
#define eCEShot ((ECamEffectorType)(cefNext+3))
#define DECLARE_RP(name) void __fastcall rp_##name(void *p) { ((pure##name *)p)->On##name(); }
#define __fastcall 
#define luabind_class_alife1(a,b,c) DEFINE_LUABIND_CLASS_WRAPPER_1(a,CWrapperAbstractALife<a>,b,c) luabind_virtual_Alife(a,CWrapperAbstractALife<a>)
#define luabind_class_abstract1(a,b,c) DEFINE_LUABIND_CLASS_WRAPPER_1(a,CWrapperAbstractSection<a>,b,c) luabind_virtual_Abstract(a,CWrapperAbstractSection<a>)
#define luabind_class_dynamic_alife1(a,b,c) DEFINE_LUABIND_CLASS_WRAPPER_1(a,CWrapperAbstractDynamicALife<a>,b,c) luabind_virtual_DynamicAlife(a,CWrapperAbstractDynamicALife<a>)
#define luabind_class_dynamic_alife2(a,b,c,d) DEFINE_LUABIND_CLASS_WRAPPER_2(a,CWrapperAbstractDynamicALife<a>,b,c,d) luabind_virtual_DynamicAlife(a,CWrapperAbstractDynamicALife<a>)
#define FILE_ATTRIBUTE_HIDDEN 0x00000002u
#define HUD_WEAPON_RT (1<<6)
#define CMD1(cls,p1) { static cls x##cls(p1); Console->AddCommand(&x##cls);}
#define ADD_TEXT_TO_VIEW3(txt,st,view) st = xr_new<CUITextWnd>(); st->SetFont(UI().Font().pFontLetterica16Russian); st->SetText(txt); st->SetTextComplexMode(true); st->SetWidth(view->GetDesiredChildWidth()); st->AdjustHeightToText(); view->AddWindow(st, true)
#define effHit (eStartEffectorID+1)
#define INVALID_SPAWN_STORY_ID ALife::_SPAWN_STORY_ID(-1)
#define SPAWN_CHUNK_DATA 0x0001
#define mtMap (1<<9)
#define mtLUA_GC (1<<6)
#define mtLevelSounds (1<<7)
#define FLAG_ENEMY_GO_CLOSER_FAST ( 1 << 4 )
#define FLAG_ENEMY_GO_CLOSER ( 1 << 2 )
#define FLAG_ENEMY_STANDING ( 1 << 6 )
#define FLAG_ENEMY_GO_FARTHER ( 1 << 3 )
#define FLAG_ENEMY_LOST_SIGHT ( 1 << 1 )
#define FLAG_ENEMY_DOESNT_SEE_ME ( 1 << 11 )
#define FLAG_ENEMY_DIE ( 1 << 0 )
#define TIXML_SNPRINTF snprintf
#define TIXML_SSCANF sscanf
#define COLOR_RED COLOR(255,0,0)
#define COLOR D3DCOLOR_XRGB
#define D3DCOLOR_XRGB(r,g,b) D3DCOLOR_ARGB(0xff, r, g, b)
#define D3DCOLOR_ARGB(a,r,g,b) ((std::uint32_t(std::uint8_t(a)) << 24) | (std::uint32_t(std::uint8_t(r)) << 16) | (std::uint32_t(std::uint8_t(g)) << 8) | std::uint32_t(std::uint8_t(b)))
#define PROF_FRAME(Name) 
#define MP_DEBUG_AUTH 0x7ebf746e
#define INFINITE 0xffffffffu
#define NEW_INSTANCE(a) Engine.External.pCreate(a)
#define mtLevelPath (1<<0)
#define mtDetailPath (1<<1)
#define VERIFY4(expr,e2,e3,e4) do {} while (0)
#define DO_NO_WAVING 0x0001
#define AXIS_X (1 << 0)
#define TA_DONT_SKIP_PREPARE false
#define AXIS_Y (1 << 1)
#define TA_EXECUTE_LOOPED false
#define SORT(x,on_x1,on_x2,on_x3,y,on_y1,on_y2,on_y3,z,on_z1,on_z2,on_z3) if(x<y){ if (x<z){if(y<z){on_z1;on_y2;on_x3;}else{on_z2;on_y1;on_x3;}} else{on_x2;on_y1;on_z3;} } else{ if (y<z) {if(x>z){ on_x1;on_z2;on_y3;}else{on_z1;on_x2;on_y3;}} else {on_x1;on_y2;on_z3;}}
#define luabind_class_monster2(a,b,c,d) DEFINE_LUABIND_CLASS_WRAPPER_2(a,CWrapperAbstractMonster<a>,b,c,d) luabind_virtual_Monster(a,CWrapperAbstractMonster<a>)
#define luabind_virtual_Monster(a,b) luabind_virtual_Creature(a,b) luabind_virtual_monster(a,b)
#define luabind_virtual_monster(a,b) DEFINE_LUABIND_VIRTUAL_FUNCTION(a,b,update)
#define luabind_class_creature1(a,b,c) DEFINE_LUABIND_CLASS_WRAPPER_1(a,CWrapperAbstractCreature<a>,b,c) luabind_virtual_Creature(a,CWrapperAbstractCreature<a>)
#define luabind_class_monster1(a,b,c) DEFINE_LUABIND_CLASS_WRAPPER_1(a,CWrapperAbstractMonster<a>,b,c) luabind_virtual_Monster(a,CWrapperAbstractMonster<a>)
#define USE_STALKER_VISION_FOR_MONSTERS 
#define mtSoundPlayer (1<<3)
#define WAYOBJECT_CHUNK_POINTS 0x0002
#define WAYOBJECT_CHUNK_LINKS 0x0003
#define OGG_COMMENT_VERSION 0x0003
#define WAVE_FORMAT_PCM 1
#define ADD_TEXT_TO_VIEW2(txt,view) CUITextWnd* pSt; ADD_TEXT_TO_VIEW3(txt,pSt,view)
#define GAME_TIME_CHUNK_DATA 0x0005
#define NO_CHARACTER_CLASS NULL
#define eCEControllerPsyHit ((ECamEffectorType)(cefNext+12))
#define mtALife (1<<8)
#define SAVE_EXTENSION ".scop"
#define ENGINE_LUA_ALIFE_UPDAGE_MANAGER_CALLBACKS 
#define SPAWN_VERSION u16(128)
#define VERIFY_BOUNDARIES(pos,bounds,obj) 
#define R_ASSERT4(expr,e2,e3,e4) do {static bool ignore_always = false; if (!ignore_always && !(expr)) ::Debug.fail(_TRE(#expr),_TRE(e2),_TRE(e3),_TRE(e4),DEBUG_INFO,ignore_always);} while(0)
#define eCEBobbing ((ECamEffectorType)(cefNext+6))
#define eCEUser ((ECamEffectorType)(cefNext+11))
#define NEUTRAL_GOODWILL CHARACTER_GOODWILL(0)
#define CLSID_OBJECT_HLAMP MK_CLSID('O','_','H','L','A','M','P',' ')
#define CLSID_EQUIPMENT_SCIENTIFIC MK_CLSID('E','Q','U','_','S','C','I','E')
#define CLSID_GAME_UI_CAPTURETHEARTEFACT MK_CLSID('U','I','_','C','T','A',' ',' ')
#define CLSID_Z_TORRID MK_CLSID('Z','_','T','O','R','R','I','D')
#define CLSID_OBJECT_W_SVD MK_CLSID('W','_','S','V','D',' ',' ',' ')
#define CLSID_OBJECT_G_RPG7 MK_CLSID('G','_','R','P','G','7',' ',' ')
#define CLSID_HUDMANAGER MK_CLSID('H','U','D','_','M','N','G','R')
#define CLSID_AI_CAT MK_CLSID('A','I','_','C','A','T',' ',' ')
#define CLSID_SPACE_RESTRICTOR MK_CLSID('S','P','A','C','E','_','R','S')
#define CLSID_IITEM_EXPLOSIVE MK_CLSID('I','I','_','E','X','P','L','O')
#define CLSID_IITEM_BANDAGE MK_CLSID('I','I','_','B','A','N','D','G')
#define CLSID_Z_DEAD MK_CLSID('Z','_','D','E','A','D',' ',' ')
#define CLSID_OBJECT_W_MAGAZINED MK_CLSID('W','_','W','M','A','G','A','Z')
#define CLSID_CL_GAME_CAPTURETHEARTEFACT MK_CLSID('C','L','_','C','T','A',' ',' ')
#define CLSID_AI_TRADER MK_CLSID('A','I','_','T','R','A','D','E')
#define CLSID_IITEM_BOLT MK_CLSID('I','I','_','B','O','L','T',' ')
#define CLSID_DEVICE_FLARE MK_CLSID('D','_','F','L','A','R','E',' ')
#define CLSID_ONLINE_OFFLINE_GROUP MK_CLSID('O','N','_','O','F','F','_','G')
#define CLSID_AI_TUSHKANO MK_CLSID('A','I','_','T','U','S','H',' ')
#define CLSID_AI_BURER MK_CLSID('A','I','_','B','U','R','E','R')
#define CLSID_GAME_UI_ARTEFACTHUNT MK_CLSID('U','I','_','A','H','U','N','T')
#define CLSID_DETECTOR_ADVANCED MK_CLSID('D','_','A','D','V','A','N','C')
#define CLSID_AF_MERCURY_BALL MK_CLSID('A','F','_','M','B','A','L','L')
#define CLSID_Z_MINCER MK_CLSID('Z','_','M','I','N','C','E','R')
#define CLSID_OBJECT_W_SCOPE MK_CLSID('W','_','S','C','O','P','E',' ')
#define CLSID_OBJECT_A_OG7B MK_CLSID('A','_','O','G','7','B',' ',' ')
#define CLSID_AI_DOG_PSY MK_CLSID('A','I','_','D','O','G','_','P')
#define CLSID_AF_ZUDA MK_CLSID('A','F','_','Z','U','D','A',' ')
#define CLSID_SPECTATOR MK_CLSID('S','P','E','C','T',' ',' ',' ')
#define CLSID_ZONE MK_CLSID('Z','_','Z','O','N','E',' ',' ')
#define CLSID_AF_FADED_BALL MK_CLSID('A','F','_','F','B','A','L','L')
#define CLSID_OBJECT_CLIMABLE MK_CLSID('O','_','C','L','M','B','L',' ')
#define CLSID_AI_GRAPH MK_CLSID('A','I','_','G','R','A','P','H')
#define CLSID_OBJECT_AMMO MK_CLSID('A','M','M','O',' ',' ',' ',' ')
#define CLSID_CL_GAME_DEATHMATCH MK_CLSID('C','L','_','D','M',' ',' ',' ')
#define CLSID_Z_RADIO MK_CLSID('Z','_','R','A','D','I','O',' ')
#define CLSID_OBJECT_ACTOR MK_CLSID('O','_','A','C','T','O','R',' ')
#define CLSID_GAME_UI_TEAMDEATHMATCH MK_CLSID('U','I','_','T','D','M',' ',' ')
#define CLSID_EQUIPMENT_EXO MK_CLSID('E','Q','U','_','E','X','O',' ')
#define CLSID_OBJECT_W_WALTHER MK_CLSID('W','_','W','A','L','T','H','R')
#define CLSID_SCRIPT_OBJECT MK_CLSID('S','C','R','P','T','O','B','J')
#define CLSID_CL_GAME_ARTEFACTHUNT MK_CLSID('C','L','_','A','H','U','N','T')
#define CLSID_OBJECT_PROJECTOR MK_CLSID('O','_','S','E','A','R','C','H')
#define CLSID_AF_CTA MK_CLSID('A','F','_','C','T','A',' ',' ')
#define CLSID_Z_AMEBA MK_CLSID('Z','_','A','M','E','B','A',' ')
#define CLSID_PH_SKELETON_OBJECT MK_CLSID('P','_','S','K','E','L','E','T')
#define CLSID_DEVICE_DOSIMETER MK_CLSID('D','_','D','S','M','E','T','R')
#define CLSID_Z_ACIDF MK_CLSID('Z','_','A','C','I','D','F',' ')
#define CLSID_PHYSICS_DESTROYABLE MK_CLSID('P','_','D','S','T','R','B','L')
#define CLSID_AI_CHIMERA MK_CLSID('A','I','_','H','I','M','E','R')
#define CLSID_AI_BLOODSUCKER MK_CLSID('A','I','_','B','L','O','O','D')
#define CLSID_OBJECT_W_GROZA MK_CLSID('W','_','G','R','O','Z','A',' ')
#define CLSID_OBJECT_A_VOG25 MK_CLSID('A','_','V','O','G','2','5',' ')
#define CLSID_SV_GAME_CAPTURETHEARTEFACT MK_CLSID('S','V','_','C','T','A',' ',' ')
#define CLSID_AF_BLACKDROPS MK_CLSID('A','F','_','B','D','R','O','P')
#define CLSID_OBJECT_W_STATMGUN MK_CLSID('W','_','S','T','M','G','U','N')
#define CLSID_EQUIPMENT_BACKPACK MK_CLSID('E','Q','_','B','A','K','P','K')
#define CLSID_SV_GAME_ARTEFACTHUNT MK_CLSID('S','V','_','A','H','U','N','T')
#define CLSID_GAME_PERSISTANT MK_CLSID('G','_','P','E','R','S','I','S')
#define CLSID_OBJECT_W_BM16 MK_CLSID('W','_','B','M','1','6',' ',' ')
#define CLSID_SCRIPT_ZONE MK_CLSID('S','C','R','I','P','T','Z','N')
#define CLSID_AI_CONTROLLER MK_CLSID('A','I','_','C','O','N','T','R')
#define CLSID_DETECTOR_SCIENTIFIC MK_CLSID('D','_','S','C','I','E','N','T')
#define CLSID_AI_ZOMBIE MK_CLSID('A','I','_','Z','O','M',' ',' ')
#define CLSID_OBJECT_BREAKABLE MK_CLSID('O','_','B','R','K','B','L',' ')
#define CLSID_OBJECT_W_USP45 MK_CLSID('W','_','U','S','P','4','5',' ')
#define CLSID_AF_GRAVI MK_CLSID('A','F','_','G','R','A','V','I')
#define CLSID_OBJECT_W_SHOTGUN MK_CLSID('W','_','S','H','O','T','G','N')
#define CLSID_AF_DUMMY MK_CLSID('A','F','_','D','U','M','M','Y')
#define CLSID_AI_DOG_PSY_PHANTOM MK_CLSID('A','I','_','D','O','G','_','F')
#define CLSID_IITEM_DOCUMENT MK_CLSID('I','I','_','D','O','C',' ',' ')
#define CLSID_Z_MBALD MK_CLSID('Z','_','M','B','A','L','D',' ')
#define CLSID_OBJECT_G_FAKE MK_CLSID('G','_','F','A','K','E',' ',' ')
#define CLSID_OBJECT_W_RPG7 MK_CLSID('W','_','R','P','G','7',' ',' ')
#define CLSID_ARTEFACT MK_CLSID('A','R','T','E','F','A','C','T')
#define CLSID_OBJECT_W_PM MK_CLSID('W','_','P','M',' ',' ',' ',' ')
#define CLSID_AI_FLESH_GROUP MK_CLSID('A','I','_','F','L','E','_','G')
#define CLSID_OBJECT_W_BINOCULAR MK_CLSID('W','_','B','I','N','O','C',' ')
#define CLSID_GAME_LEVEL MK_CLSID('G','_','L','E','V','E','L',' ')
#define CLSID_IITEM_ANTIRAD MK_CLSID('I','I','_','A','N','T','I','R')
#define CLSID_OBJECT_HOLDER_ENT MK_CLSID('O','_','H','L','D','R','_','E')
#define CLSID_IITEM_MEDKIT MK_CLSID('I','I','_','M','E','D','K','I')
#define CLSID_OBJECT_W_VINTOREZ MK_CLSID('W','_','V','I','N','T',' ',' ')
#define CLSID_OBJECT_W_FN2000 MK_CLSID('W','_','F','N','2','0','0','0')
#define CLSID_AI_PHANTOM MK_CLSID('A','I','_','P','H','A','N','T')
#define CLSID_OBJECT_W_AK74 MK_CLSID('W','_','A','K','7','4',' ',' ')
#define CLSID_AI_FLESH MK_CLSID('A','I','_','F','L','E','S','H')
#define CLSID_AI_BOAR MK_CLSID('A','I','_','B','O','A','R',' ')
#define CLSID_AI_SNORK MK_CLSID('A','I','_','S','N','O','R','K')
#define CLSID_OBJECT_W_SSRS MK_CLSID('_','W','_','S','S','R','S',' ')
#define CLSID_AI_DOG_RED MK_CLSID('A','I','_','D','O','G','_','R')
#define CLSID_GAME_UI_SINGLE MK_CLSID('U','I','_','S','I','N','G','L')
#define CLSID_AF_ELECTRIC_BALL MK_CLSID('A','F','_','E','B','A','L','L')
#define CLSID_AI_CROW MK_CLSID('A','I','_','C','R','O','W',' ')
#define CLSID_CL_GAME_SINGLE MK_CLSID('C','L','_','S','I','N','G','L')
#define CLSID_Z_NOGRAVITY MK_CLSID('Z','_','N','O','G','R','A','V')
#define CLSID_EQUIPMENT_STALKER MK_CLSID('E','Q','U','_','S','T','L','K')
#define CLSID_VEHICLE_HELICOPTER MK_CLSID('C','_','H','L','C','P','T','R')
#define CLSID_Z_RUSTYH MK_CLSID('Z','_','R','U','S','T','Y','H')
#define CLSID_GAME_UI_DEATHMATCH MK_CLSID('U','I','_','D','M',' ',' ',' ')
#define CLSID_DEVICE_PDA MK_CLSID('D','_','P','D','A',' ',' ',' ')
#define CLSID_GRENADE_F1 MK_CLSID('G','_','F','1',' ',' ',' ',' ')
#define CLSID_AI_DOG_BLACK MK_CLSID('A','I','_','D','O','G','_','B')
#define CLSID_SV_GAME_SINGLE MK_CLSID('S','V','_','S','I','N','G','L')
#define CLSID_AF_THORN MK_CLSID('A','F','_','T','H','O','R','N')
#define CLSID_DEVICE_FLASHLIGHT MK_CLSID('D','_','F','L','A','L','I','T')
#define CLSID_AI_STALKER MK_CLSID('A','I','_','S','T','L',' ',' ')
#define CLSID_OBJECT_PHYSIC MK_CLSID('O','_','P','H','Y','S','I','C')
#define CLSID_OBJECT_W_SILENCER MK_CLSID('W','_','S','I','L','E','N','C')
#define CLSID_EQUIPMENT_MILITARY MK_CLSID('E','Q','U','_','M','L','T','R')
#define CLSID_OBJECT_W_MAGAZWGL MK_CLSID('W','_','W','M','A','G','G','L')
#define CLSID_OBJECT_W_SVU MK_CLSID('W','_','S','V','U',' ',' ',' ')
#define CLSID_OBJECT_A_M209 MK_CLSID('A','_','M','2','0','9',' ',' ')
#define CLSID_Z_BFUZZ MK_CLSID('Z','_','B','F','U','Z','Z',' ')
#define CLSID_AF_RUSTY_HAIR MK_CLSID('A','F','_','R','H','A','I','R')
#define CLSID_CL_GAME_TEAMDEATHMATCH MK_CLSID('C','L','_','T','D','M',' ',' ')
#define CLSID_SV_GAME_TEAMDEATHMATCH MK_CLSID('S','V','_','T','D','M',' ',' ')
#define CLSID_Z_CAMPFIRE MK_CLSID('Z','_','C','F','I','R','E',' ')
#define CLSID_OBJECT_W_LR300 MK_CLSID('W','_','L','R','3','0','0',' ')
#define CLSID_DETECTOR_ELITE MK_CLSID('D','_','E','L','I','T','E',' ')
#define CLSID_AF_BAST MK_CLSID('A','F','_','B','A','S','T',' ')
#define CLSID_EQUIPMENT_HELMET MK_CLSID('E','Q','_','H','L','M','E','T')
#define CLSID_AF_GALANTINE MK_CLSID('A','F','_','G','A','L','A','N')
#define CLSID_OBJECT_W_VAL MK_CLSID('W','_','V','A','L',' ',' ',' ')
#define CLSID_IITEM_ATTACH MK_CLSID('I','I','_','A','T','T','C','H')
#define CLSID_SV_GAME_DEATHMATCH MK_CLSID('S','V','_','D','M',' ',' ',' ')
#define CLSID_OBJECT_W_HPSA MK_CLSID('W','_','H','P','S','A',' ',' ')
#define CLSID_LEVEL_CHANGER MK_CLSID('L','V','L','C','H','N','G','R')
#define CLSID_IITEM_BOTTLE MK_CLSID('I','I','_','B','O','T','T','L')
#define CLSID_INVENTORY_BOX MK_CLSID('O','_','I','N','V','B','O','X')
#define CLSID_Z_TEAM_BASE MK_CLSID('Z','_','T','E','A','M','B','S')
#define CLSID_DETECTOR_SIMPLE MK_CLSID('D','_','S','I','M','D','E','T')
#define CLSID_OBJECT_W_RG6 MK_CLSID('W','_','R','G','6',' ',' ',' ')
#define CLSID_AI_RAT MK_CLSID('A','I','_','R','A','T',' ',' ')
#define CLSID_AI_POLTERGEIST MK_CLSID('A','I','_','P','O','L','T','R')
#define CLSID_AI_GIANT MK_CLSID('A','I','_','G','I','A','N','T')
#define CLSID_AI_FRACTURE MK_CLSID('A','I','_','F','R','A','C','T')
#define CLSID_GRENADE_RGD5 MK_CLSID('G','_','R','G','D','5',' ',' ')
#define CLSID_AF_BLACK_GRAVI MK_CLSID('A','F','_','B','G','R','A','V')
#define CLSID_IITEM_FOOD MK_CLSID('I','I','_','F','O','O','D',' ')
#define CLSID_CAR MK_CLSID('C','_','N','I','V','A',' ',' ')
#define CLSID_OBJECT_W_GLAUNCHER MK_CLSID('W','_','G','L','A','U','N','C')
#define CLSID_AF_NEEDLES MK_CLSID('A','F','_','N','E','E','D','L')
#define CLSID_SMART_ZONE MK_CLSID('S','M','R','T','Z','O','N','E')
#define CLSID_OBJECT_W_FORT MK_CLSID('W','_','F','O','R','T',' ',' ')
#define CLSID_Z_GALANT MK_CLSID('Z','_','G','A','L','A','N','T')
#define HUD_CROSSHAIR (1<<0)
#define C_WHITE D3DCOLOR_RGBA(0xff, 0xff, 0xff, 0xff)
#define D3DCOLOR_RGBA(r,g,b,a) D3DCOLOR_ARGB(a, r, g, b)
#define HUD_CROSSHAIR_RT2 (1<<9)
#define GET_RANDOM(a_vector) (a_vector[Random.randI(a_vector.size())])
#define _getcwd getcwd
#define _utimbuf utimbuf
#define _A_HIDDEN 0x02
#define CHECK_OR_EXIT(expr,message) do {if (!(expr)) ::Debug.do_exit(message);} while (0)
#define INVALID_SET_FILE_POINTER 0xffffffffu
#define FILE_CURRENT SEEK_CUR
#define CFS_HeaderChunkID (666)
#define _stat stat
#define _A_SUBDIR 0x10
#define _strnicmp strncasecmp
#define FILE_BEGIN SEEK_SET
#define __except(condition) catch (...)
#define _CPU_FEATURE_SSSE3 0x0020
#define _CPU_FEATURE_3DNOW 0x0008
#define _CPU_FEATURE_SSE 0x0002
#define _CPU_FEATURE_SSE4_2 0x0080
#define _CPU_FEATURE_SSE4_1 0x0040
#define _CPU_FEATURE_SSE2 0x0004
#define PROF_THREAD(Name) 
#define _CPU_FEATURE_SSE3 0x0010
#define _CPU_FEATURE_HTT 0x0200
#define _CPU_FEATURE_MMX 0x0001
#define CLSID_OBJECT_PLAYERS_BAG MK_CLSID('M','P','_','P','L','B','A','G')
#define CLSID_OBJECT_W_KNIFE MK_CLSID('W','_','K','N','I','F','E',' ')
#define CLSID_DEVICE_TORCH MK_CLSID('D','_','T','O','R','C','H',' ')
#define RPOINT_CHUNK POINT_BASE+ptRPoint
#define POINT_BASE 0x2000
#define _strlwr strlwr
#define EFS (*xr_EFS)
#define MB_ICONERROR 0x00000010u
#define XRSOUND_API 
#define CLONE_MTL_SOUND_DO(_res_,_mtl_pair_,_a_vector_) { _res_.clone(GET_RANDOM(_mtl_pair_->_a_vector_),st_Effect,sg_SourceType); }
#define effNightvision (eStartEffectorID+5)
#define ACTIONS_POINTS_SECT "action_points"
#define DEFAULT_SAMPLE_COUNT 32
#define SAFE_WRAP(func) static_cast<typename SafeWrap<decltype(func), func>::type>(SafeWrap<decltype(func), func>::call)
#define _game_data_ "$game_data$"
#define LA_CYCLIC (1<<0)
#define DLL_PROCESS_DETACH 0u
#define DLL_PROCESS_ATTACH 1u
#define R_VIEWPORT_NEAR 0.005f
#define LA_TEXTURECOLOR (1<<3)
#define HUD_WEAPON_RT2 (1<<11)
#define LA_TEXTCOLOR (1<<2)
#define NAMESPACE_LEVEL_EXPORTS 
#define LA_ONLYALPHA (1<<1)
#define eCEZoom ((ECamEffectorType)(cefNext+4))
#define WEAPON_ININITE_QUEUE -1
#define NEW_ANIMS 
#define CMD3(cls,p1,p2,p3) { static cls x##cls(p1,p2,p3); Console->AddCommand(&x##cls);}
#define CMD4(cls,p1,p2,p3,p4) { static cls x##cls(p1,p2,p3,p4); Console->AddCommand(&x##cls);}
#define FILE_SHARE_WRITE 0x00000002u
#define FILE_MAP_ALL_ACCESS 0x001fu
#define FILE_SHARE_READ 0x00000001u
#define _SH_DENYNO 0
#define O_SEQUENTIAL 0
#define OPEN_EXISTING 3u
#define FILE_MAP_READ 0x0004u
#define filelength _filelength
#define GENERIC_WRITE 0x40000000u
#define GENERIC_READ 0x80000000u
#define PAGE_READWRITE 0x04u
#define _close close
#define _S_IREAD S_IREAD
#define PAGE_READONLY 0x02u
#define _O_RDONLY O_RDONLY
#define TENDTO_SPEED_AIM 1.0f
#define TENDTO_SPEED_RET_AIM 5.0f
#define INERT_MIN_ANGLE_AIM 3.5f
#define TENDTO_SPEED_RET 5.0f
#define TENDTO_SPEED 1.0f
#define SCOPE_ATTACH_IDX 2
#define INERT_MIN_ANGLE 0.0f
#define ORIGIN_OFFSET_AIM 0.015f, 0.015f, 0.01f, 0.005f
#define ORIGIN_OFFSET 0.04f, 0.04f, 0.04f, 0.02f
#define ERP_S(k_p,k_d,s) ((s*(k_p)) / (((s)*(k_p)) + (k_d)))
#define GAMEMTL_NONE_IDX u16(-1)
#define CFM_S(k_p,k_d,s) (1.f / (((s)*(k_p)) + (k_d)))
#define DAMPING(cfm,erp) ((1.f-(erp))/(cfm))
#define ERP(k_p,k_d) ERP_S(k_p,k_d,fixed_step)
#define CFM(k_p,k_d) CFM_S(k_p,k_d,fixed_step)
#define is_state(state,type) (((state & type) == type) && (state != eStateUnknown))
#define DEFINE_MIXED_DELEGATE_SCRIPT(type,name_str) template <> void type::script_register(lua_State *L) { module(L) [ class_<type>(name_str) .def( constructor<>()) .def( constructor<type::lua_object_type, type::lua_function_type>()) .def("bind", static_cast<void (type::*)(typename type::lua_object_type, typename type::lua_function_type)>(&type::bind)) .def("clear", &type::clear) ]; };
#define FRUSTUM_P_LRTB (FRUSTUM_P_LEFT|FRUSTUM_P_RIGHT|FRUSTUM_P_TOP|FRUSTUM_P_BOTTOM)
#define FRUSTUM_P_FAR (1<<5)
#define eCEFall ((ECamEffectorType)(cefNext+1))
#define eCEDOF ((ECamEffectorType)(cefNext+16))
#define INV_GRID_WIDTH 50.0f
#define INV_GRID_HEIGHT 50.0f
#define CMD_START (1<<0)
#define CMD_STOP (1<<1)
#define P_MAXFLOAT 1.0e16f
#define ONEOVERSQRT2PI (1.f/SQRT2PI)
#define SQRT2PI 2.506628274631000502415765284811045253006f
#define UI_BASE_WIDTH 1024.0f
#define ASP_CHECK_CORPSE (1 << 2)
#define ASP_MOVE_SMELLING (1 << 14)
#define SKIP_IF_AGGRESSIVE true
#define CALLOC(type,count) xr_alloc<type>(count)
#define CALLBACK 
#define UNUSED(...) (void)(__VA_ARGS__)
#define eCEActorMoving ((ECamEffectorType)(cefNext+18))
#define static_cast_checked static_cast
#define TIXML_STRING xr_string
#define TIXML_USE_STL 
#define MIN_OF(x,on_x,y,on_y,z,on_z) if(x<y){ if (x<z) {on_x;} else {on_z;} } else{ if (y<z) {on_y;} else {on_z;}}
#define MAX_OF(x,on_x,y,on_y,z,on_z) if(x>y){ if (x>z) {on_x;} else {on_z;} } else{ if (y>z) {on_y;} else {on_z;}}
#define VIEWPORT_NEAR Device.ViewportNear
#define UI_BASE_HEIGHT 768.0f
#define DAY_LENGTH 86400.f
#define PROF_EVENT(Name) 
#define READ_IF_EXISTS(ltx,method,section,name,default_value) (((ltx)->line_exist(section, name)) ? ((ltx)->method(section, name)) : (default_value))
#define NET_TAG_NONMERGED 0xE0
#define NET_LOG_PACKETS 0
#define NET_GUARANTEEDPACKET_IGNORE 1
#define DPNSEND_IMMEDIATELLY 0x0100
#define NET_GUARANTEEDPACKET_DEFAULT 0
#define NET_GUARANTEEDPACKET_SEPARATE 2
#define NET_TAG_MERGED 0xE1
#define NO_COMMUNITY_INDEX CHARACTER_COMMUNITY_INDEX(-1)
#define REG_PRIORITY_LOW 0x11111111ul
#define REG_PRIORITY_HIGH 0x33333333ul
#define ALIFE_CHUNK_DATA 0x0000
#define DTOR(x) ((x)*M_PI/180.0)
#define AINT_BIG_EPSILON (.01f)
#define AINT_EPSILON (1e-5f)
#define INVALID_STORY_ID ALife::_STORY_ID(-1)
#define USE_HEAD_BONE_PART_FAKE 
#define COMBAT_BODY_STATE_OVERRIDE 
#define COLOR_GREEN COLOR(0,255,0)
#define ASP_MOVE_BKWD (1 << 0)
#define ASP_STAND_SCARED (1 << 5)
#define FLAG_ENEMY_DOESNT_KNOW_ABOUT_ME ( 1 << 9 )
#define FLAG_ENEMY_STATS_NOT_READY ( 1 << 12 )
#define FLAG_ENEMY_GO_FARTHER_FAST ( 1 << 5 )
#define ASP_THREATEN (1 << 6)
#define ASP_ATTACK_RUN (1 << 11)
#define THROW3 VERIFY3
#define VERIFY3(expr,e2,e3) do {} while (0)
#define todo(x) message( __FILE__LINE__" TODO : " #x "\n" )
#define TODO(x) message( __FILE__LINE__"\n" " ------------------------------------------------\n" "| TODO : " #x "\n" " -------------------------------------------------\n" )
#define __FILE__LINE__ __FILE__ "(" QUOTE(__LINE__) ") : "
#define QUOTE(x) _QUOTE(x)
#define _QUOTE(x) # x
#define USE_LEVEL_TIME 
#define USE_LAST_LEVEL_TIME 
#define ALIFE_VERSION 0x0006
#define UCalc_Interval (u32(100))
#define cpmatrix(u,v) CopyMemory(u,v,sizeof(Matrix))
#define NO_GOODWILL -type_max(CHARACTER_GOODWILL)
#define DEFINE_LUA_WRAPPER_METHOD_R2P2_V2(v_func_name,t1,t2) virtual void v_func_name(t1 p1, t2& p2) { try { call<void>(#v_func_name,p1,&p2); } catch(...) { } } static void v_func_name##_static(inherited* ptr, t1 p1, t2* p2) { ptr->self_type::inherited::v_func_name(p1,*p2); }
#define DEFINE_LUA_WRAPPER_METHOD_R2P1_V1(v_func_name,t1) virtual void v_func_name(t1& p1) { try { call<void>(#v_func_name,&p1); } catch(...) { } } static void v_func_name##_static(inherited* ptr, t1* p1) { ptr->self_type::inherited::v_func_name(*p1); }
#define DEFINE_LUA_WRAPPER_CONST_METHOD_1(v_func_name,ret_type,t1) virtual ret_type v_func_name(t1 p1) const { return ::luabind::call_member<ret_type>(this,#v_func_name,p1); } static ret_type v_func_name##_static(const inherited* ptr, t1 p1) { return ptr->self_type::inherited::v_func_name(p1); }
#define DEFINE_LUABIND_CLASS_WRAPPER_0(type,wrapper,name) luabind::class_<type, luabind::no_bases, wrapper>(name)
#define DEFINE_LUA_WRAPPER_METHOD_1(v_func_name,ret_type,t1) virtual ret_type v_func_name(t1 p1) { try { return ::luabind::call_member<ret_type>(this,#v_func_name,p1); } CAST_FAILED(v_func_name,ret_type) catch(...) { return ((ret_type)(0)); } } static ret_type v_func_name##_static(inherited* ptr, t1 p1) { return ptr->self_type::inherited::v_func_name(p1); }
#define CAST_FAILED(v_func_name,ret_type) 
#define DEFINE_LUA_WRAPPER_METHOD_V1(v_func_name,t1) virtual void v_func_name(t1 p1) { try { ::luabind::call_member<void>(this,#v_func_name,p1); } catch(...) { } } static void v_func_name##_static(inherited* ptr, t1 p1) { ptr->self_type::inherited::v_func_name(p1); }
#define DEFINE_LUA_WRAPPER_METHOD_0(v_func_name,ret_type) virtual ret_type v_func_name() { try { return ::luabind::call_member<ret_type>(this,#v_func_name); } CAST_FAILED(v_func_name,ret_type) catch(...) { return ((ret_type)(0)); } } static ret_type v_func_name##_static(inherited* ptr) { return ptr->self_type::inherited::v_func_name(); }
#define DEFINE_LUA_WRAPPER_METHOD_V0(v_func_name) virtual void v_func_name() { try { ::luabind::call_member<void>(this,#v_func_name); } catch(...) { } } static void v_func_name##_static(inherited* ptr) { ptr->self_type::inherited::v_func_name(); }
#define DEFINE_LUABIND_CLASS_WRAPPER_4(type,wrapper,name,base1,base2,base3,base4) luabind::class_<type, bases<base1, base2, base3, base4>, wrapper>(name)
#define DEFINE_LUA_WRAPPER_METHOD_R2P1_V2(v_func_name,t1,t2) virtual void v_func_name(t1& p1, t2 p2) { try { call<void>(#v_func_name,&p1,p2); } catch(...) { } } static void v_func_name##_static(inherited* ptr, t1* p1, t2 p2) { ptr->self_type::inherited::v_func_name(*p1,p2); }
#define DEFINE_LUA_WRAPPER_CONST_METHOD_0(v_func_name,ret_type) virtual ret_type v_func_name() const { try { return ::luabind::call_member<ret_type>(this,#v_func_name); } CAST_FAILED(v_func_name,ret_type) catch(...) { return ((ret_type)(0)); } } static ret_type v_func_name##_static(const inherited* ptr) { return ptr->self_type::inherited::v_func_name(); }
#define INI_FILE_EXTENDED_EXPORTS 
#define GP_UNIQUENICK_LEN 32
#define HUD_CROSSHAIR_RT (1<<5)
#define PROTECT_API 
#define TEAM_COUNT 4
#define SQUAD_HIERARCHY_HOLDER_USE_LEADER 
#define HIT_STACK_SIZE 2
#define STRCONCAT(dest,...) do { xray::core::detail::string_tupples STRCONCAT_tupples_unique_identifier(__VA_ARGS__); u32 STRCONCAT_buffer_size = STRCONCAT_tupples_unique_identifier.size(); xray::core::detail::check_stack_overflow(STRCONCAT_buffer_size); (dest) = (LPSTR)_alloca(STRCONCAT_buffer_size); STRCONCAT_tupples_unique_identifier.concat (dest); } while (0)
#define _alloca alloca
#define DEF_MAP(N,K,T) typedef xr_map< K, T > N; typedef N::iterator N##_it;
#define _RANK_COUNT 5
#define DEFINE_LIST(T,N,I) typedef xr_list< T > N; typedef N::iterator I;
#define OUT_MESSAGE(s1,s2) 
#define CROCKETLAUNCHER_CHANGE 
#define EXPLOSIVE_CHANGE 
#define CAR_NEW 
#define CROSS_TABLE_CHUNK_VERSION 0
#define CROSS_TABLE_CHUNK_DATA 1
#define VPUSH(a) ((a).x), ((a).y), ((a).z)
#define MAX_LEGS_COUNT 4
#define HUD_DRAW_RT2 (1<<12)
#define NO_REPUTATION -type_max(CHARACTER_REPUTATION_VALUE)
#define NO_RANK -type_max(CHARACTER_RANK_VALUE)
#define REG_PRIORITY_NORMAL 0x22222222ul
#define SERVER_ENTITY_DECLARE_BEGIN3(__A,__B,__C,__D) class __A : public __B, public __C, public __D { typedef __B inherited1; typedef __C inherited2; typedef __D inherited3; public: SERVER_ENTITY_SCRIPT_METHODS
#define SERVER_ENTITY_SCRIPT_METHODS DECLARE_SCRIPT_REGISTER_FUNCTION
#define DECLARE_SCRIPT_REGISTER_FUNCTION public: static void script_register(lua_State *);
#define SPAWN_ANTIFREEZE 
#define NET_SPAWN_AFTER_CALLBACKS 
#define MOUSE_INPUT_CALLBACKS 
#define INPUT_CALLBACKS 
#define ACTOR_BEFORE_DEATH_CALLBACK 
#define EXTENDED_ITEM_CALLBACKS 
#define EXTENDED_WEAPON_CALLBACKS 
#define HOLDERCUSTOM_NEW 
#define ENABLE_CAR 
#define PROJECTOR_NEW 
#define GAME_OBJECT_TESTING_EXPORTS 
#define _DECLARE_FUNCTION14(A,D) D* A ()
#define GAME_OBJECT_EXTENDED_EXPORTS 
#define STATIONARYMGUN_NEW 
#define START_PROFILE(a) {
#define STOP_PROFILE }
#define THROW2 VERIFY2
#define VERIFY2(expr,e2) do {} while (0)
#define SERVER_ENTITY_DECLARE_BEGIN0(__A) class __A { public: SERVER_ENTITY_SCRIPT_METHODS
#define SERVER_ENTITY_DECLARE_BEGIN(__A,__B) class __A : public __B { typedef __B inherited; public: SERVER_ENTITY_SCRIPT_METHODS
#define SERVER_ENTITY_DECLARE_END public: virtual void UPDATE_Read (NET_Packet& P); virtual void UPDATE_Write (NET_Packet& P); virtual void STATE_Read (NET_Packet& P, u16 size); virtual void STATE_Write (NET_Packet& P); SERVER_ENTITY_EDITOR_METHODS };
#define SERVER_ENTITY_EDITOR_METHODS 
#define SERVER_ENTITY_DECLARE_BEGIN2(__A,__B,__C) class __A : public __B, public __C { typedef __B inherited1; typedef __C inherited2; public: SERVER_ENTITY_SCRIPT_METHODS
#define MORE_INVENTORY_SLOTS 
#define DEF_DEQUE(N,T) typedef xr_deque< T > N; typedef N::iterator N##_it;
#define DEF_VECTOR(N,T) typedef xr_vector< T > N; typedef N::iterator N##_it;
#define DECLARE_MIXED_DELEGATE_SCRIPT(type) template <> void type::script_register(lua_State *L);
#define MAX_PLAYERS_COUNT 32
#define DEFINE_DEQUE(T,N,I) typedef xr_deque< T > N; typedef N::iterator I;
#define THROW VERIFY
#define VERIFY(expr) do {} while (0)
#define XRAY_EXCEPTIONS 0
#define DEFINE_PHITEM_LIST(T,N,I) typedef CPHItemList<T> N; typedef CPHItemList<T>::iterator I;
#define DECLARE_PHLIST_ITEM(class_name) friend class CPHItemList<class_name>; friend class CPHItemList<class_name>::iterator; class_name* next; class_name** tome;
#define _stricmp strcasecmp
#define XRPHYSICS_API 
#define XRSOUND_EDITOR_API 
#define PARTICLES_API 
#define XRNETSERVER_API 
#define DPNSEND_NOCOMPLETE 0x0001u
#define DPNSEND_NONSEQUENTIAL 0x0002u
#define DPNSEND_PRIORITY_HIGH 0x0004u
#define DPNSEND_GUARANTEED 0x0008u
#define XRXMLPARSER_API 
#define flt_max type_max(float)
#define flt_min type_min(float)
#define type_min(T) (-std::numeric_limits<T>::max())
#define CFREE(ptr) xr_free(ptr)
#define _read read
#define INVALID_HANDLE_VALUE reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-1))
#define _snprintf snprintf
#define O_BINARY 0
#define _utime utime
#define _write write
#define __pragma(...) 
#define _cdecl 
#define _stdcall 
#define FIXME(x) message( __FILE__LINE__"\n" " ------------------------------------------------\n" "| FIXME : " #x "\n" " -------------------------------------------------\n" )
#define CFS_CompressMark (1ul << 31ul)
#define _O_WRONLY O_WRONLY
#define SH_DENYWR 0
#define _fdopen fdopen
#define _O_CREAT O_CREAT
#define FILE_ATTRIBUTE_READONLY 0x00000001u
#define _O_TRUNC O_TRUNC
#define _O_BINARY 0
#define strcmpi strcasecmp
#define BENCH_SEC_SIGN 
#define BI_NONE (u16(-1))
#define DETAIL_SLOT_SIZE 2.f
#define RDEVICE Device
#define DETAIL_RADIUS 
#define NODEFAULT __builtin_unreachable()
#define ZeroMemory(pointer,size) std::memset((pointer), 0, (size))
#define DEFINE_MAP(K,T,N,I) typedef xr_map< K , T > N; typedef N::iterator I;
#define OPTIMIZE_CALCULATE_BONES 
#define MAX_MB_CHARS 4096
#define xr_pure_interface struct
#define RGB(red,green,blue) (static_cast<DWORD>(static_cast<BYTE>(red)) | (static_cast<DWORD>(static_cast<BYTE>(green)) << 8) | (static_cast<DWORD>(static_cast<BYTE>(blue)) << 16))
#define ECORE_API 
#define BENCH_SEC_SCRAMBLEMEMBER2 
#define TREE_WIND_EFFECT 
#define BENCH_SEC_SCRAMBLEVTBL3 
#define BENCH_SEC_SCRAMBLEVTBL1 
#define SPATIAL_CHANGE 
#define BENCH_SEC_SCRAMBLEVTBL2 
#define STATIC_CHECK(expr,msg) { CompileTimeError<((expr) != 0)> ERROR_##msg; (void)ERROR_##msg; }
#define __inline inline
#define XRCDB_API 
#define FATAL(description) Debug.fatal(DEBUG_INFO,description)
#define R_ASSERT2(expr,e2) do {static bool ignore_always = false; if (!ignore_always && !(expr)) ::Debug.fail(_TRE(#expr),_TRE(e2),DEBUG_INFO,ignore_always);} while(0)
#define DECLARE_MESSAGE(name) DECLARE_MESSAGE_CL(name, )
#define DECLARE_MESSAGE_CL(name,calling) extern ENGINE_API RP_FUNC rp_##name; class ENGINE_API pure##name { public: virtual void calling On##name(void)=0; }
#define ENGINE_API 
#define _BCL __stdcall
#define __stdcall 
#define ECO_RENDER 
#define BENCH_SEC_SCRAMBLEMEMBER1 
#define DEFINE_SET_PRED(T,N,I,P) typedef xr_set< T, P > N; typedef N::iterator I;
#define DEFINE_MAP_PRED(K,T,N,I,P) typedef xr_map< K, T, P > N; typedef N::iterator I;
#define R_ASSERT(expr) do {static bool ignore_always = false; if (!ignore_always && !(expr)) ::Debug.fail(_TRE(#expr),DEBUG_INFO,ignore_always);} while(0)
#define _vsnprintf vsnprintf
#define TRACE_QZERO_TOLERANCE 0.1f
#define FALSE 0
#define flt_zero type_zero(float)
#define type_zero(T) (std::numeric_limits<T>::min())
#define _copysign copysign
#define ICN __declspec (noinline)
#define __declspec(...) 
#define MASTER_GOLD 
#define stricmp strcasecmp
#define _MAX_PATH MAX_PATH
#define __int64 long long
#define XR_PLATFORM_POSIX 1
#undef FLT_MIN
#define FLT_MIN flt_min
#define ICF __forceinline
#define __forceinline inline __attribute__((always_inline))
#undef FLT_MAX
#define FLT_MAX flt_max
#define NON_FATAL_VERIFY 
#define __cdecl 
#define IC inline
#define XRCORE_API 
#define XR_PRINTF_FORMAT(string,first) __attribute__((__format__(__printf__, string, first)))
#define DEFINE_VECTOR(T,N,I) typedef xr_vector< T > N; typedef N::iterator I;
#define DEFINE_SET(T,N,I) typedef xr_set< T > N; typedef N::iterator I;
#define TRUE 1
#define LUABIND_NO_EXCEPTIONS 
#define FS (*xr_FS)
#define DLL_API
#define fast_dynamic_cast dynamic_cast
#define interface struct
#define xr_stdcall __stdcall
