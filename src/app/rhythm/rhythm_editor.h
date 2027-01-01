// The beatmap editor: the video with its orbs, a timeline with the sound, and the settings of the song. Every finished change is
// saved to the file at once and can be undone.
#pragma once
#include "app/file_picker.h"
#include "app/menu/menu_kit.h"
#include "app/rhythm/rhythm_view.h"
#include "engine/video/video_player.h"
#include "game/rhythm/auto_map.h"
#include "game/rhythm/rhythm_game.h"
#include "game/settings/settings.h"
#include <future>
#include <string>
#include <vector>

class RhythmEditor {
public:
    enum class Exit { None, Menu, Play, PlayFromHere };

    // isNew: the first orbs are placed by listening to the song.
    RhythmEditor(const std::filesystem::path& file, const Beatmap& map, bool isNew, VideoPlayer& video, FilePicker& picker, HWND window);
    void update(float dt);
    // place: image of the room, for who prefers it to the video.
    Exit draw(MenuKit& kit, Settings& settings, ID3D11ShaderResourceView* place);
    void finish();  // before closing: waits for what is still being done and saves
    void changeVideo(const std::filesystem::path& video);
    const Beatmap& map() const { return map_; }
    double time() const { return time_; }
    void goTo(double time);

private:
    void togglePlay();
    void listen();
    void placeFirstOrbs(const AutoMap& found);
    double end() const { return map_.end > 0 ? map_.end : video_.duration(); }  // of the part that is played
    void commit();  // when a change is finished: file and undo
    void undo(std::vector<Beatmap>& from, std::vector<Beatmap>& to);
    void addOrb(float x, float y);
    void removeOrb(unsigned id);
    void tapBeat();
    double snapped(double time) const { return snap_ ? map_.snap(time) : time; }

    void shortcuts();
    // Each one in its place of the screen, in the units of the menus.
    Exit toolbar(MenuKit& kit);
    void preview(MenuKit& kit, ImVec2 at, ImVec2 room, ID3D11ShaderResourceView* place);  // place: null to show the video
    void transport(MenuKit& kit, Settings& settings, float y);
    void songBar(MenuKit& kit, float y);
    void timeline(MenuKit& kit, ImVec2 at, ImVec2 size);
    void panel(MenuKit& kit, ImVec2 at, ImVec2 size);
    float orbRows(MenuKit& kit, ImVec2 at, ImVec2 size);  // where they end
    void orbList(MenuKit& kit, ImVec2 at, ImVec2 size);
    void songRows(MenuKit& kit, ImVec2 at, ImVec2 size);
    void videoCopy(MenuKit& kit);

    std::filesystem::path file_;
    Beatmap map_, saved_;
    std::vector<Beatmap> undo_, redo_;
    VideoPlayer& video_;
    FilePicker& picker_;
    HWND window_;
    SongClock clock_;
    std::future<std::vector<float>> reading_;
    std::vector<float> peaks_;  // loudness of the song, for the timeline
    std::future<AutoMap> listening_;  // only in a new beatmap
    int placedCount_ = -1;  // what came out of it; format on draw
    float placedBpm_ = 0;
    size_t placedAt_ = 0;  // changes until then: the text goes away with the next one
    std::future<std::filesystem::path> copying_;  // the video going to the folder of the beatmap
    bool copyFailed_ = false;

    float unit_ = 1;  // pixels in each unit of the menus
    bool showsSong_ = false;  // in the panel: the settings of the song, or the orbs
    double time_ = 0;
    bool playing_ = false, mustSeek_ = false, snap_ = false, saveFailed_ = false;
    float rate_ = 1;
    OrbType tool_ = OrbType::Tap;
    float newHold_ = 1000;  // ms
    unsigned selected_ = 0;
    std::vector<double> beats_;  // taps on the beat key

    enum class Drag { None, Place, Length, Move, Seek, Time, End, CutStart, CutEnd } drag_ = Drag::None;
    ImVec2 grab_;
    double grabTime_ = 0;
    float pixelsPerSecond_ = 0;
    double viewStart_ = 0;
};
