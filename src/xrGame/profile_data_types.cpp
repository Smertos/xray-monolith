#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#define KEY_AwardAchillesHeel 24
#define KEY_AwardAchillesHeelLastRewardDate 25
#define KEY_AwardAvenger 56
#define KEY_AwardAvengerLastRewardDate 57
#define KEY_AwardBlackList 66
#define KEY_AwardBlackListLastRewardDate 67
#define KEY_AwardBlitzkrieg 16
#define KEY_AwardBlitzkriegLastRewardDate 17
#define KEY_AwardCherub 58
#define KEY_AwardCherubLastRewardDate 59
#define KEY_AwardClimber 34
#define KEY_AwardClimberLastRewardDate 35
#define KEY_AwardDeadlyAccuracy 52
#define KEY_AwardDeadlyAccuracyLastRewardDate 53
#define KEY_AwardDignity 60
#define KEY_AwardDignityLastRewardDate 61
#define KEY_AwardDoubleShotDoubleKill 32
#define KEY_AwardDoubleShotDoubleKillLastRewardDate 33
#define KEY_AwardDryVictory 18
#define KEY_AwardDryVictoryLastRewardDate 19
#define KEY_AwardFasterThanBullets 26
#define KEY_AwardFasterThanBulletsLastRewardDate 27
#define KEY_AwardHarvestTime 28
#define KEY_AwardHarvestTimeLastRewardDate 29
#define KEY_AwardInvincibleFury 40
#define KEY_AwardInvincibleFuryLastRewardDate 41
#define KEY_AwardLightingReflexes 44
#define KEY_AwardLightingReflexesLastRewardDate 45
#define KEY_AwardLucky 64
#define KEY_AwardLuckyLastRewardDate 65
#define KEY_AwardMad 22
#define KEY_AwardMadLastRewardDate 23
#define KEY_AwardMarksMan 48
#define KEY_AwardMarksManLastRewardDate 49
#define KEY_AwardMasscare 10
#define KEY_AwardMasscareLastRewardDate 11
#define KEY_AwardMultichampion 20
#define KEY_AwardMultichampionLastRewardDate 21
#define KEY_AwardOculist 42
#define KEY_AwardOculistLastRewardDate 43
#define KEY_AwardOpener 36
#define KEY_AwardOpenerLastRewardDate 37
#define KEY_AwardOverwhelmingSuperiority 14
#define KEY_AwardOverwhelmingSuperiorityLastRewardDate 15
#define KEY_AwardParanoia 12
#define KEY_AwardParanoiaLastRewardDate 13
#define KEY_AwardPeaceAmbassador 50
#define KEY_AwardPeaceAmbassadorLastRewardDate 51
#define KEY_AwardRemembrance 54
#define KEY_AwardRemembranceLastRewardDate 55
#define KEY_AwardSilentDeath 68
#define KEY_AwardSilentDeathLastRewardDate 69
#define KEY_AwardSkewer 30
#define KEY_AwardSkewerLastRewardDate 31
#define KEY_AwardSprinterStopper 46
#define KEY_AwardSprinterStopperLastRewardDate 47
#define KEY_AwardStalkerFlair 62
#define KEY_AwardStalkerFlairLastRewardDate 63
#define KEY_AwardToughy 38
#define KEY_AwardToughyLastRewardDate 39
#define KEY_BestScore_BackstabsKillsInRow 5
#define KEY_BestScore_BleedKillsInRow 8
#define KEY_BestScore_ExplosiveKillsInRow 9
#define KEY_BestScore_EyeKillsInRow 7
#define KEY_BestScore_HeadshotsKillsInRow 6
#define KEY_BestScore_KillsInRow 3
#define KEY_BestScore_KnifeKillsInRow 4
#define STAT_AwardAchillesHeel 1
#define STAT_AwardAchillesHeelLastRewardDate 2
#define STAT_AwardAvenger 3
#define STAT_AwardAvengerLastRewardDate 4
#define STAT_AwardBlackList 5
#define STAT_AwardBlackListLastRewardDate 6
#define STAT_AwardBlitzkrieg 7
#define STAT_AwardBlitzkriegLastRewardDate 8
#define STAT_AwardCherub 9
#define STAT_AwardCherubLastRewardDate 10
#define STAT_AwardClimber 11
#define STAT_AwardClimberLastRewardDate 12
#define STAT_AwardDeadlyAccuracy 13
#define STAT_AwardDeadlyAccuracyLastRewardDate 14
#define STAT_AwardDignity 15
#define STAT_AwardDignityLastRewardDate 16
#define STAT_AwardDoubleShotDoubleKill 17
#define STAT_AwardDoubleShotDoubleKillLastRewardDate 18
#define STAT_AwardDryVictory 19
#define STAT_AwardDryVictoryLastRewardDate 20
#define STAT_AwardFasterThanBullets 21
#define STAT_AwardFasterThanBulletsLastRewardDate 22
#define STAT_AwardHarvestTime 23
#define STAT_AwardHarvestTimeLastRewardDate 24
#define STAT_AwardInvincibleFury 25
#define STAT_AwardInvincibleFuryLastRewardDate 26
#define STAT_AwardLightingReflexes 27
#define STAT_AwardLightingReflexesLastRewardDate 28
#define STAT_AwardLucky 29
#define STAT_AwardLuckyLastRewardDate 30
#define STAT_AwardMad 31
#define STAT_AwardMadLastRewardDate 32
#define STAT_AwardMarksman 33
#define STAT_AwardMarksmanLastRewardDate 34
#define STAT_AwardMasscare 35
#define STAT_AwardMasscareLastRewardDate 36
#define STAT_AwardMultichampion 37
#define STAT_AwardMultichampionLastRewardDate 38
#define STAT_AwardOculist 39
#define STAT_AwardOculistLastRewardDate 40
#define STAT_AwardOpener 41
#define STAT_AwardOpenerLastRewardDate 42
#define STAT_AwardOwerwhelmingSuperiority 43
#define STAT_AwardOwerwhelmingSuperiorityLastRewardDate 44
#define STAT_AwardParanoia 45
#define STAT_AwardParanoiaLastRewardDate 46
#define STAT_AwardPeaceAmbassador 47
#define STAT_AwardPeaceAmbassadorLastRewardDate 48
#define STAT_AwardRemembrance 49
#define STAT_AwardRemembranceLastRewardDate 50
#define STAT_AwardSilentDeath 51
#define STAT_AwardSilentDeathLastRewardDate 52
#define STAT_AwardSkewer 53
#define STAT_AwardSkewerLastRewardDate 54
#define STAT_AwardSprinterStopper 55
#define STAT_AwardSprinterStopperLastRewardDate 56
#define STAT_AwardStalkerFlair 57
#define STAT_AwardStalkerFlairLastRewardDate 58
#define STAT_AwardToughy 59
#define STAT_AwardToughyLastRewardDate 60
#define STAT_BestScore_BackstabsKillsInRow 61
#define STAT_BestScore_BleedKillsInRow 62
#define STAT_BestScore_ExplosiveKillsInRow 63
#define STAT_BestScore_EyeKillsInRow 64
#define STAT_BestScore_HeadshotsKillsInRow 65
#define STAT_BestScore_KillsInRow 66
#define STAT_BestScore_KnifeKillsInRow 67
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base21;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "profile_data_types.h"
#endif

namespace gamespy_profile
{
	LPCSTR const profile_table_name = "PlayerStats_v1";

	LPCSTR const profile_store_file_name = "mp_profile.ltx";
	LPCSTR const award_count_line = "count";
	LPCSTR const award_rdate_line = "rdate";
	LPCSTR const best_score_value_line = "value";
	LPCSTR const profile_data_section = "profile_data";
	LPCSTR const profile_id_line = "id";
	LPCSTR const profile_last_submit_time = "last_submit";

	static char const* awards_names[at_awards_count] =
	{
		"mp_award_massacre",
		"mp_award_paranoia",
		"mp_award_overwhelming_superiority",
		"mp_award_blitzkrieg",
		"mp_award_dry_victory",
		"mp_award_multichampion",
		"mp_award_mad",
		"mp_award_achilles_heel",
		"mp_award_fater_than_bullets",
		"mp_award_harvest_time",
		"mp_award_skewer",
		"mp_award_double_shot_double_kill",
		"mp_award_climber",
		"mp_award_opener",
		"mp_award_toughy",
		"mp_award_invincible_fury",
		"mp_award_oculist",
		"mp_award_lightning_reflexes",
		"mp_award_sprinter_stopper",
		"mp_award_marksman",
		"mp_award_peace_ambassador",
		"mp_award_deadly_accuracy",
		"mp_award_remembrance",
		"mp_award_avenger",
		"mp_award_cherub",
		"mp_award_dignity",
		"mp_award_stalker_flair",
		"mp_award_lucky",
		"mp_award_black_list",
		"mp_award_silent_death",
	};

	static u16 award_atlas_keys_map[at_awards_count][ap_award_params_count] =
	{
		{KEY_AwardMasscare, KEY_AwardMasscareLastRewardDate}, //mp_award_massacre
		{KEY_AwardParanoia, KEY_AwardParanoiaLastRewardDate}, //mp_award_paranoia
		{KEY_AwardOverwhelmingSuperiority, KEY_AwardOverwhelmingSuperiorityLastRewardDate},
		//mp_award_overwhelming_superiority
		{KEY_AwardBlitzkrieg, KEY_AwardBlitzkriegLastRewardDate}, //mp_award_blitzkrieg
		{KEY_AwardDryVictory, KEY_AwardDryVictoryLastRewardDate}, //mp_award_dry_victory
		{KEY_AwardMultichampion, KEY_AwardMultichampionLastRewardDate}, //mp_award_multichampion
		{KEY_AwardMad, KEY_AwardMadLastRewardDate}, //mp_award_mad
		{KEY_AwardAchillesHeel, KEY_AwardAchillesHeelLastRewardDate}, //mp_award_achilles_heel
		{KEY_AwardFasterThanBullets, KEY_AwardFasterThanBulletsLastRewardDate}, //mp_award_fater_than_bullets
		{KEY_AwardHarvestTime, KEY_AwardHarvestTimeLastRewardDate}, //mp_award_harvest_time
		{KEY_AwardSkewer, KEY_AwardSkewerLastRewardDate}, //mp_award_skewer
		{KEY_AwardDoubleShotDoubleKill, KEY_AwardDoubleShotDoubleKillLastRewardDate}, //mp_award_double_shot_double_kill
		{KEY_AwardClimber, KEY_AwardClimberLastRewardDate}, //mp_award_climber
		{KEY_AwardOpener, KEY_AwardOpenerLastRewardDate}, //mp_award_opener
		{KEY_AwardToughy, KEY_AwardToughyLastRewardDate}, //mp_award_toughy
		{KEY_AwardInvincibleFury, KEY_AwardInvincibleFuryLastRewardDate}, //mp_award_invincible_fury
		{KEY_AwardOculist, KEY_AwardOculistLastRewardDate}, //mp_award_oculist
		{KEY_AwardLightingReflexes, KEY_AwardLightingReflexesLastRewardDate}, //mp_award_lightning_reflexes
		{KEY_AwardSprinterStopper, KEY_AwardSprinterStopperLastRewardDate}, //mp_award_sprinter_stopper
		{KEY_AwardMarksMan, KEY_AwardMarksManLastRewardDate}, //mp_award_marksman
		{KEY_AwardPeaceAmbassador, KEY_AwardPeaceAmbassadorLastRewardDate}, //mp_award_peace_ambassador
		{KEY_AwardDeadlyAccuracy, KEY_AwardDeadlyAccuracyLastRewardDate}, //mp_award_deadly_accuracy
		{KEY_AwardRemembrance, KEY_AwardRemembranceLastRewardDate}, //mp_award_remembrance
		{KEY_AwardAvenger, KEY_AwardAvengerLastRewardDate}, //mp_award_avenger
		{KEY_AwardCherub, KEY_AwardCherubLastRewardDate}, //mp_award_cherub
		{KEY_AwardDignity, KEY_AwardDignityLastRewardDate}, //mp_award_dignity
		{KEY_AwardStalkerFlair, KEY_AwardStalkerFlairLastRewardDate}, //mp_award_stalker_flair
		{KEY_AwardLucky, KEY_AwardLuckyLastRewardDate}, //mp_award_lucky
		{KEY_AwardBlackList, KEY_AwardBlackListLastRewardDate}, //mp_award_black_list
		{KEY_AwardSilentDeath, KEY_AwardSilentDeathLastRewardDate}, //mp_award_silent_death
	};

	static u16 award_atlas_stats_map[at_awards_count][ap_award_params_count] =
	{
		{STAT_AwardMasscare, STAT_AwardMasscareLastRewardDate}, //mp_award_massacre
		{STAT_AwardParanoia, STAT_AwardParanoiaLastRewardDate}, //mp_award_paranoia
		{STAT_AwardOwerwhelmingSuperiority, STAT_AwardOwerwhelmingSuperiorityLastRewardDate},
		//mp_award_overwhelming_superiority
		{STAT_AwardBlitzkrieg, STAT_AwardBlitzkriegLastRewardDate}, //mp_award_blitzkrieg
		{STAT_AwardDryVictory, STAT_AwardDryVictoryLastRewardDate}, //mp_award_dry_victory
		{STAT_AwardMultichampion, STAT_AwardMultichampionLastRewardDate}, //mp_award_multichampion
		{STAT_AwardMad, STAT_AwardMadLastRewardDate}, //mp_award_mad
		{STAT_AwardAchillesHeel, STAT_AwardAchillesHeelLastRewardDate}, //mp_award_achilles_heel
		{STAT_AwardFasterThanBullets, STAT_AwardFasterThanBulletsLastRewardDate}, //mp_award_fater_than_bullets
		{STAT_AwardHarvestTime, STAT_AwardHarvestTimeLastRewardDate}, //mp_award_harvest_time
		{STAT_AwardSkewer, STAT_AwardSkewerLastRewardDate}, //mp_award_skewer
		{STAT_AwardDoubleShotDoubleKill, STAT_AwardDoubleShotDoubleKillLastRewardDate},
		//mp_award_double_shot_double_kill
		{STAT_AwardClimber, STAT_AwardClimberLastRewardDate}, //mp_award_climber
		{STAT_AwardOpener, STAT_AwardOpenerLastRewardDate}, //mp_award_opener
		{STAT_AwardToughy, STAT_AwardToughyLastRewardDate}, //mp_award_toughy
		{STAT_AwardInvincibleFury, STAT_AwardInvincibleFuryLastRewardDate}, //mp_award_invincible_fury
		{STAT_AwardOculist, STAT_AwardOculistLastRewardDate}, //mp_award_oculist
		{STAT_AwardLightingReflexes, STAT_AwardLightingReflexesLastRewardDate}, //mp_award_lightning_reflexes
		{STAT_AwardSprinterStopper, STAT_AwardSprinterStopperLastRewardDate}, //mp_award_sprinter_stopper
		{STAT_AwardMarksman, STAT_AwardMarksmanLastRewardDate}, //mp_award_marksman
		{STAT_AwardPeaceAmbassador, STAT_AwardPeaceAmbassadorLastRewardDate}, //mp_award_peace_ambassador
		{STAT_AwardDeadlyAccuracy, STAT_AwardDeadlyAccuracyLastRewardDate}, //mp_award_deadly_accuracy
		{STAT_AwardRemembrance, STAT_AwardRemembranceLastRewardDate}, //mp_award_remembrance
		{STAT_AwardAvenger, STAT_AwardAvengerLastRewardDate}, //mp_award_avenger
		{STAT_AwardCherub, STAT_AwardCherubLastRewardDate}, //mp_award_cherub
		{STAT_AwardDignity, STAT_AwardDignityLastRewardDate}, //mp_award_dignity
		{STAT_AwardStalkerFlair, STAT_AwardStalkerFlairLastRewardDate}, //mp_award_stalker_flair
		{STAT_AwardLucky, STAT_AwardLuckyLastRewardDate}, //mp_award_lucky
		{STAT_AwardBlackList, STAT_AwardBlackListLastRewardDate}, //mp_award_black_list
		{STAT_AwardSilentDeath, STAT_AwardSilentDeathLastRewardDate}, //mp_award_silent_death
	};

	char const* get_award_name(enum_awards_t award)
	{
		VERIFY(award < at_awards_count);
		return awards_names[award];
	}

	u16 get_award_id_key(enum_awards_t award)
	{
		VERIFY(award < at_awards_count);
		return award_atlas_keys_map[award][ap_award_id];
	}

	u16 get_award_reward_date_key(enum_awards_t award)
	{
		VERIFY(award < at_awards_count);
		return award_atlas_keys_map[award][ap_award_rdate];
	}

	u16 get_award_id_stat(enum_awards_t award)
	{
		VERIFY(award < at_awards_count);
		return award_atlas_stats_map[award][ap_award_id];
	}

	enum_awards_t get_award_by_stat_name(char const* stat_name)
	{
		for (int i = 0; i < at_awards_count; ++i)
		{
			if (!xr_strcmp(
				stat_name,
				ATLAS_GET_STAT_NAME(award_atlas_stats_map[i][ap_award_id])
			))
			{
				return static_cast<enum_awards_t>(i);
			}
		}
		return static_cast<enum_awards_t>(at_awards_count);
	}

	u16 get_award_reward_date_stat(enum_awards_t award)
	{
		VERIFY(award < at_awards_count);
		return award_atlas_stats_map[award][ap_award_rdate];
	}

	// best scores -----

	static char const* best_score_names[bst_score_types_count] =
	{
		"mp_bst_kills_in_row",
		"mp_bst_kinife_kills_in_row",
		"mp_bst_backstabs_in_row",
		"mp_bst_head_shots_in_row",
		"mp_bst_eye_kills_in_row",
		"mp_bst_bleed_kills_in_row",
		"mp_bst_explosive_kills_in_row"
	}; //static char const * best_score_names[bst_score_types_count]

	static u16 best_scores_atlas_keys_map[bst_score_types_count] =
	{
		KEY_BestScore_KillsInRow,
		KEY_BestScore_KnifeKillsInRow,
		KEY_BestScore_BackstabsKillsInRow,
		KEY_BestScore_HeadshotsKillsInRow,
		KEY_BestScore_EyeKillsInRow,
		KEY_BestScore_BleedKillsInRow,
		KEY_BestScore_ExplosiveKillsInRow
	}; //static u16 best_scores_atlas_keys_map[bst_score_types_count]

	static u16 best_scores_atlas_stats_map[bst_score_types_count] =
	{
		STAT_BestScore_KillsInRow,
		STAT_BestScore_KnifeKillsInRow,
		STAT_BestScore_BackstabsKillsInRow,
		STAT_BestScore_HeadshotsKillsInRow,
		STAT_BestScore_EyeKillsInRow,
		STAT_BestScore_BleedKillsInRow,
		STAT_BestScore_ExplosiveKillsInRow
	}; //static u16 best_scores_atlas_stats_map[bst_score_types_count]

	char const* get_best_score_name(enum_best_score_type bst)
	{
		VERIFY(bst < bst_score_types_count);
		return best_score_names[bst];
	}

	u16 get_best_score_id_key(enum_best_score_type bst)
	{
		VERIFY(bst < bst_score_types_count);
		return best_scores_atlas_keys_map[bst];
	}

	u16 get_best_score_id_stat(enum_best_score_type bst)
	{
		VERIFY(bst < bst_score_types_count);
		return best_scores_atlas_stats_map[bst];
	}

	enum_best_score_type get_best_score_type_by_sname(char const* stat_name)
	{
		for (int i = 0; i < bst_score_types_count; ++i)
		{
			if (!xr_strcmp(
				stat_name,
				ATLAS_GET_STAT_NAME(best_scores_atlas_stats_map[i])
			))
			{
				return static_cast<enum_best_score_type>(i);
			}
		}
		return static_cast<enum_best_score_type>(bst_score_types_count);
	}
} //namespace gamespy_profile
