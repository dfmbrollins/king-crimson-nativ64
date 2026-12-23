#include "audio_api.hpp"

#define FM_INSTANCE fm_s0
#include "game_audio_api.inc"
#undef FM_INSTANCE
#define FM_INSTANCE fm_s1
#include "game_audio_api.inc"
#undef FM_INSTANCE
#define FM_INSTANCE fm_s2
#include "game_audio_api.inc"
#undef FM_INSTANCE
#define FM_INSTANCE fm_s3
#include "game_audio_api.inc"
#undef FM_INSTANCE
#define FM_INSTANCE fm_s4
#include "game_audio_api.inc"
#undef FM_INSTANCE
#define FM_INSTANCE fm_s5
#include "game_audio_api.inc"
#undef FM_INSTANCE

namespace fm {

#define FM_TABLE(ns) \
    {&ns::game_audio_install, &ns::game_audio_uninstall, &ns::game_audio_station_count, &ns::game_audio_station_hash, \
     &ns::game_audio_set_lengths, &ns::game_audio_set_custom_left, &ns::game_feed_push, &ns::game_feed_set_boost_db, \
     &ns::game_feed_flush, &ns::game_feed_depth, &ns::game_feed_hand_depth, &ns::game_feed_ahead, \
     &ns::game_audio_song_sent, &ns::game_audio_set_custom_playing, &ns::game_audio_custom_heard, &ns::game_audio_stats}

const AudioApi& audio_api(int k)
{
    static const AudioApi tables[kMaxStations] = {FM_TABLE(fm_s0), FM_TABLE(fm_s1), FM_TABLE(fm_s2),
                                                  FM_TABLE(fm_s3), FM_TABLE(fm_s4), FM_TABLE(fm_s5)};
    return tables[k >= 0 && k < kMaxStations ? k : 0];
}

} // namespace fm
