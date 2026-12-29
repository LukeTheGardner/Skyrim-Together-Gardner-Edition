#pragma once

/**
 * @brief Dispatched whenever an actor talks
 */
struct DialogueEvent
{
    DialogueEvent(uint32_t aActorID, String aVoiceFile, uint32_t aSceneID, uint32_t aScenePhase, bool aMenuSpeaker, bool aShared)
        : ActorID(aActorID)
        , VoiceFile(aVoiceFile)
        , SceneID(aSceneID)
        , ScenePhase(aScenePhase)
        , MenuSpeaker(aMenuSpeaker)
        , Shared(aShared)
    {
    }

    uint32_t ActorID;
    String VoiceFile;
    uint32_t SceneID; // Scene the line is spoken in, 0 for player dialogue menu lines and lines outside scenes
    uint32_t ScenePhase; // The scene's current phase when the line started
    bool MenuSpeaker;
    bool Shared; // Whether the other games hear it from here
    float Length{}; // In seconds. Zero or less if nothing was to hear.
};
