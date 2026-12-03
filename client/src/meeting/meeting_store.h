// Meetings in app.db (add-meeting-capture design D5, migration 1200): one row per detected or manually captured meeting
// with its state, calendar match, audio directory, transcript segments and speaker names, and the series the user
// opted in for automatic capture.
#pragma once

#include "base/json.h"
#include "base/result.h"
#include "storage/database.h"
#include "storage/kv_state.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace wb::meeting {

// offered -> notice -> capturing [-> interrupted -> capturing] -> pending -> transcribing -> summarizing -> done; declined, discarded (policy revoked
// during the capture), failed, unsupported (language) and expired (pending audio deleted by retention) end it.
struct SpeakerMeta {
    std::string by = "unknown";  // auto | user | unknown
    long long at_ms = 0;
};

struct MeetingRecord {
    std::string id, thread_id, state, source, app, title, event_id, series_id, event_link;
    std::vector<std::string> attendees;
    long long detected_at = 0, started_at = 0, ended_at = 0;
    unsigned pid = 0;
    std::string audio_dir;
    bool audio_deleted = false, user_started = false;
    std::string language, error, action_id, run_id;
    json segments = json::array();
    std::map<std::string, std::string> speakers;
    // Who gave each speaker its name (add-evaluation-export design D2, migration 2801): auto or user, with the time
    // of a user rename. A speaker without an entry was named before this was recorded (unknown).
    std::map<std::string, SpeakerMeta> speaker_meta;
    // The meeting vocabulary from the matched calendar event (improve-meeting-capture-quality D2, migration 1700).
    std::vector<std::string> vocabulary;
    // Live transcription keeps the segments that start before this and decodes from here on (migration 2100,
    // show-meeting-transcription-progress D1); 0: nothing transcribed live yet.
    long long live_from_ms = 0;
};

class MeetingStore {
public:
    explicit MeetingStore(Database& db) : db_(db), state_(db, "meeting_state") {}
    Status put(const MeetingRecord& m);
    std::optional<MeetingRecord> get(const std::string& id);
    std::optional<MeetingRecord> by_action(const std::string& action_id);
    std::vector<MeetingRecord> list(int limit = 100);
    std::vector<MeetingRecord> in_states(const std::vector<std::string>& states);
    Status remove(const std::string& id);

    Status add_series(const std::string& series_id, const std::string& title, long long now);
    Status remove_series(const std::string& series_id);
    bool has_series(const std::string& series_id);
    std::vector<std::pair<std::string, std::string>> series();  // (id, title)

    // The user's vocabulary terms (User Vocabulary Terms), oldest first.
    std::vector<std::string> terms();
    Status add_term(const std::string& term, long long now);
    Status remove_term(const std::string& term);

    // Small values of the meeting service: "speed" (meeting ms transcribed per ms) and "language" (the remembered
    // Record meeting language).
    std::optional<std::string> state_value(const std::string& key);
    Status set_state_value(const std::string& key, const std::string& value);

private:
    Database& db_;
    KvState state_;
};

}  // namespace wb::meeting
