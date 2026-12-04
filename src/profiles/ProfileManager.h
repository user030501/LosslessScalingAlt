#pragma once
#include <vector>
#include <string>
#include <optional>
#include "GameProfile.h"

namespace lsalt {

// Owns the list of game profiles, persists them to disk (via the same
// %LOCALAPPDATA%\LSAlt directory ConfigManager uses) and provides simple
// lookup helpers the Capture Engine (Phase 2) will later use to match a
// running process to a profile.
class ProfileManager {
public:
    ProfileManager();

    void Load();
    void Save() const;

    const std::vector<GameProfile>& Profiles() const { return m_profiles; }
    GameProfile* AtIndex(int index);

    GameProfile* Find(const std::string& displayName);
    GameProfile* FindByExecutable(const std::string& executableName);
    // -1 if not found. Lets callers that hold a GameProfile* (e.g. a match
    // from FindByExecutable) also update AppState::selectedProfileIndex,
    // which the UI addresses by index rather than by pointer.
    int IndexOf(const std::string& displayName) const;

    // Inserts a new profile, or overwrites the existing one with the same
    // display name, then persists the full list to disk.
    void AddOrUpdate(const GameProfile& profile);

    // Apply a profile to the running system (scaling, texture pool, performance manager)
    // Returns true on success, false if validation fails.
    bool ApplyProfile(const GameProfile& profile);

    // Validate a profile – checks required fields (fpsLimit >=0, scalingAlgorithm valid, etc.)
    // Returns empty string on success, otherwise error description.
    std::string Validate(const GameProfile& profile) const;
    bool Remove(const std::string& displayName); // built-in profiles cannot be removed
    bool MigrateIfNeeded();

    std::wstring ProfilesFilePath() const;

private:
    std::vector<GameProfile> m_profiles;
};

} // namespace lsalt
