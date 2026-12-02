#pragma once

#include "FastEngine/C_scene.hpp"
#include "FastEngine/extensions/C_signalGenerator.hpp"
#include "FastEngine/network/C_server.hpp"
#include "FastEngine/object/C_objButton.hpp"
#include "FastEngine/object/C_objRectangleShape.hpp"
#include "FastEngine/object/C_objSprite.hpp"
#include "FastEngine/object/C_objSpriteBatches.hpp"
#include "FastEngine/object/C_objText.hpp"
#include "FastEngine/object/C_object.hpp"

#include "../share/network.hpp"
#include "box2d/box2d.h"
#include "updater.hpp"
#include <memory>

#include "fish.hpp"

//F_TAG_MAJOR, F_TAG_MINOR and F_TAG_PATCH are defined by CMake from the project version
#define F_TAG_STR                                                                                                      \
    "v" GRUPDATER_TOSTRING(F_TAG_MAJOR) "." GRUPDATER_TOSTRING(F_TAG_MINOR) "." GRUPDATER_TOSTRING(F_TAG_PATCH)
#define F_TAG                                                                                                          \
    updater::Tag                                                                                                       \
    {                                                                                                                  \
        F_TAG_MAJOR, F_TAG_MINOR, F_TAG_PATCH                                                                          \
    }
#define F_OWNER "JonathSpirit"
#define F_REPO "ProjectFichillsh"
#define F_TEMP_DIR "temp/"
#define F_COLLECTION_FILE "fish_collection.json"

#define F_TESTING_MINIGAME 0 // Set to 1 to test the minigame without waiting for the fish countdown

#define F_GAME_CHECK_TIME_MS 200
#define F_GAME_FISH_COUNTDOWN_MAX 180
#define F_GAME_FISH_COUNTDOWN_MIN 30

#define F_PHYSICS_TIMESTEP (1.0f / 60.0f)
#define F_PHYSICS_SUBSTEP_COUNT 4
#define F_PHYSICS_MAX_FRAME_TIME 0.25f

#define F_MINIGAME_DIFFICULTY_START 0.0f
#define F_MINIGAME_DIFFICULTY_RARITY_COMMON 30.0f
#define F_MINIGAME_DIFFICULTY_RARITY_UNCOMMON 60.0f
#define F_MINIGAME_DIFFICULTY_RARITY_RARE 90.0f
#define F_MINIGAME_DIFFICULTY_STAR_MULTIPLIER 5.0f
#define F_MINIGAME_DIFFICULTY_RANDOM_VARIATION 10.0f
#define F_MINIGAME_DIFFICULTY_MAX                                                                                      \
    (F_MINIGAME_DIFFICULTY_START + F_MINIGAME_DIFFICULTY_RARITY_RARE +                                                 \
     F_FISH_STAR_MAX * F_MINIGAME_DIFFICULTY_STAR_MULTIPLIER + F_MINIGAME_DIFFICULTY_RANDOM_VARIATION)
#define F_MINIGAME_TIME_MAX 16.0f
#define F_MINIGAME_TIME_MIN 10.0f
#define F_MINIGAME_TIME_DELTA 0.01f
#define F_MINIGAME_SINUS_QUANTITY_MAX 5.0f
#define F_MINIGAME_SINUS_QUANTITY_MIN 1.0f
//Fish movement (ratios of the slider capacity, from the easiest to the hardest fish)
#define F_MINIGAME_FISH_VELOCITY_RATIO_MIN 0.15f
#define F_MINIGAME_FISH_VELOCITY_RATIO_MAX 0.65f
#define F_MINIGAME_FISH_ACCELERATION_RATIO_MIN 0.2f
#define F_MINIGAME_FISH_ACCELERATION_RATIO_MAX 0.6f
//Fish behaviour (EASY = difficulty 0, HARD = difficulty max)
#define F_MINIGAME_FISH_PAUSE_MIN_EASY 1.0f
#define F_MINIGAME_FISH_PAUSE_MIN_HARD 0.15f
#define F_MINIGAME_FISH_PAUSE_MAX_EASY 2.0f
#define F_MINIGAME_FISH_PAUSE_MAX_HARD 0.6f
#define F_MINIGAME_FISH_JUMP_MIN_EASY 0.1f  //Ratio of the gauge size
#define F_MINIGAME_FISH_JUMP_MIN_HARD 0.25f //Ratio of the gauge size
#define F_MINIGAME_FISH_JUMP_MAX_EASY 0.4f  //Ratio of the gauge size
#define F_MINIGAME_FISH_JUMP_MAX_HARD 1.0f  //Ratio of the gauge size
#define F_MINIGAME_FISH_SPEED_RATIO_MIN_EASY 0.5f
#define F_MINIGAME_FISH_SPEED_RATIO_MIN_HARD 0.7f
#define F_MINIGAME_FISH_FEINT_RATE_EASY 0.0f //Direction change per second while moving
#define F_MINIGAME_FISH_FEINT_RATE_HARD 0.4f //Direction change per second while moving
#define F_MINIGAME_FISH_START_PAUSE 1.0f     //Time given to the player at the start, fish stay at the center
//Fish drift (slow sinus from the signal generator)
#define F_MINIGAME_DRIFT_AMPLITUDE_MIN 3.0f
#define F_MINIGAME_DRIFT_AMPLITUDE_MAX 10.0f
#define F_MINIGAME_DRIFT_FREQ_MIN 0.15f
#define F_MINIGAME_DRIFT_FREQ_MAX 0.5f
#define F_MINIGAME_DRIFT_BUDGET_RATIO 0.25f //Max part of the velocity/acceleration budget used by the drift

#define F_MINIGAME_SLIDER_ACCELERATION 600.0f
#define F_MINIGAME_SLIDER_MAX_VELOCITY 200.0f
#define F_MINIGAME_SLIDER_FRICTION 180.0f

#define F_MINIGAME_LOOSING_HEARTS_SPEED 2.0f
#define F_MINIGAME_HEARTS_COUNT 3

#define F_MINIGAME_WAITING_KEY_TIME 1.5f

#define F_COLLECTION_MAX_COL 2
#define F_COLLECTION_MAX_ROW 3

#define F_MINIGAME_DEBUG_SHOW_GRAPHS 0

class Player;

class GameHandler
{
public:
    using FishCollectionData = std::unordered_map<std::string, FishInstance>;

    GameHandler(fge::Scene& scene, fge::net::ClientSideNetUdp& network);
    ~GameHandler();

    void createWorld();
    [[nodiscard]] b2WorldId getWorld() const;
    void pushStaticCollider(fge::RectFloat const& rect);
    void updateWorld(fge::DeltaTime const& deltaTime);

    [[nodiscard]] Player* getPlayer() const;
    [[nodiscard]] fge::Scene& getScene() const;

    void update(fge::DeltaTime const& deltaTime);

    void pushCaughtFishEvent(std::string const& fishName) const;
    void pushChatEvent(std::string const& chat) const;

    bool loadPlayerCollectionFromFile();
    void savePlayerCollectionToFile() const;
    [[nodiscard]] FishCollectionData const& getFishPlayerCollection() const;

    enum NewRecords : uint8_t
    {
        RECORD_NONE = 0,
        RECORD_STARS = 1 << 0,
        RECORD_WEIGHT = 1 << 1,
        RECORD_LENGTH = 1 << 2,
        RECORD_ALL = RECORD_STARS | RECORD_WEIGHT | RECORD_LENGTH
    };
    using NewRecords_t = std::underlying_type_t<NewRecords>;
    NewRecords_t addFishToPlayerCollection(FishInstance const& fish);

    void sellAllFishes(fge::Vector2f const& sellerPosition);
    void addMoney(float money);
    float getMoney() const;

    void openPlayerCollection();
    void closePlayerCollection();
    [[nodiscard]] bool isPlayerCollectionOpen() const;

    fge::CallbackHandler<float> _onMoneyChange;

private:
    b2WorldId g_bworld{};
    float g_physicsAccumulator = 0.0f;
    fge::DeltaTime g_checkTime{0};
    fge::Scene* g_scene;
    fge::net::ClientSideNetUdp* g_network;
    unsigned int g_fishCountDown = 0;
    FishCollectionData g_fishPlayerCollection;
    std::vector<FishInstance> g_caughtFishes;
    float g_money{0.0f};
};

extern std::unique_ptr<GameHandler> gGameHandler;

class Minigame : public fge::Object
{
public:
    Minigame() = default;
    ~Minigame() override = default;

    FGE_OBJ_UPDATE_DECLARE
    FGE_OBJ_DRAW_DECLARE

    void first(fge::Scene& scene) override;
    void removed(fge::Scene& scene) override;

    void callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) override;

    char const* getClassName() const override;
    char const* getReadableClassName() const override;

    [[nodiscard]] fge::RectFloat getGlobalBounds() const override;
    [[nodiscard]] fge::RectFloat getLocalBounds() const override;

private:
    enum class States
    {
        POPPING_KEY,
        WAITING_INPUT,
        FISH_TIME,
        GAMING
    } g_state = States::POPPING_KEY;

    FishInstance g_fishReward;
    float g_difficulty{0.0f};
    fge::SignalGeneratorF g_signalGenerator;
    fge::SignalF g_fishTrajectory;
    float g_currentTime{0.0f};
    float g_fishRemainingTime{0.0f};
    std::array<fge::ObjSprite, F_MINIGAME_HEARTS_COUNT> g_hearts;

    fge::ObjRectangleShape g_gauge;
    fge::ObjRectangleShape g_gaugeSlider;
    fge::ObjSprite g_frame;
    fge::ObjSprite g_fish;
    fge::ObjSprite g_fishTime;
    fge::ObjText g_keyToPress;
    fge::ObjSprite g_keyToPressCircle;
    std::shared_ptr<fge::vulkan::TextureImage> g_keyToPressTexture;
    fge::Surface g_keyToPressSurface;
    float g_keyToPressAngle = 0.0f;
    uint32_t g_unicodeKeyToPress = 0;

    float g_sliderVelocity = 0.0f;
};

class SellingFish : public fge::Object
{
public:
    SellingFish() = default;
    SellingFish(FishInstance const& instance,
                fge::Vector2f const& startPosition,
                float timeStart,
                fge::Vector2f const& endPosition);
    ~SellingFish() override = default;

    FGE_OBJ_UPDATE_DECLARE
    FGE_OBJ_DRAW_DECLARE

    void first(fge::Scene& scene) override;

    void callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) override;

    char const* getClassName() const override;
    char const* getReadableClassName() const override;

    [[nodiscard]] fge::RectFloat getGlobalBounds() const override;
    [[nodiscard]] fge::RectFloat getLocalBounds() const override;

private:
    FishInstance g_fishInstance;
    fge::ObjSprite g_fish;
    fge::ObjText g_moneyText;
    fge::Vector2f g_endPosition;
    fge::Vector2f g_startPosition;
    float g_timeStart{0.0f};
    float g_time{0.0f};
    float g_fishValue{0.0f};
    uint8_t g_alpha{0};
    enum class States
    {
        IDLE_HIDDEN,
        MOVING,
        HIDING,
        MONEY_TEXT
    } g_state = States::IDLE_HIDDEN;
};

class FishAward : public fge::Object
{
public:
    FishAward() = default;
    FishAward(FishInstance const& fishReward, GameHandler::NewRecords_t newRecords);
    ~FishAward() override = default;

    FGE_OBJ_UPDATE_DECLARE
    FGE_OBJ_DRAW_DECLARE

    void first(fge::Scene& scene) override;

    void callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) override;

    char const* getClassName() const override;
    char const* getReadableClassName() const override;

    [[nodiscard]] fge::RectFloat getGlobalBounds() const override;
    [[nodiscard]] fge::RectFloat getLocalBounds() const override;

private:
    FishInstance g_fishReward;
    fge::ObjSprite g_fish;
    fge::ObjSpriteBatches g_stars;
    fge::ObjText g_text;
    fge::ObjText g_textFishAttributes;
    fge::ObjText g_newRecordsText;
    fge::ObjText g_newStarsRecordText;
    GameHandler::NewRecords_t g_newRecords;
    float g_currentTime = 0.0f;
    fge::Vector2f g_positionGoal;
};

class MultiplayerFishAward : public fge::Object
{
public:
    MultiplayerFishAward() = default;
    MultiplayerFishAward(std::string const& fishName, fge::Vector2f const& position);
    ~MultiplayerFishAward() override = default;

    FGE_OBJ_UPDATE_DECLARE
    FGE_OBJ_DRAW_DECLARE

    void first(fge::Scene& scene) override;

    void callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) override;

    char const* getClassName() const override;
    char const* getReadableClassName() const override;

    [[nodiscard]] fge::RectFloat getGlobalBounds() const override;
    [[nodiscard]] fge::RectFloat getLocalBounds() const override;

private:
    fge::ObjSprite g_fish;
    fge::ObjText g_text;
    float g_currentTime = 0.0f;
    fge::Vector2f g_positionGoal;
};

class FishCollection : public fge::Object
{
public:
    FishCollection() = default;
    ~FishCollection() override = default;

    FGE_OBJ_UPDATE_DECLARE
    FGE_OBJ_DRAW_DECLARE

    void first(fge::Scene& scene) override;

    void callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) override;

    char const* getClassName() const override;
    char const* getReadableClassName() const override;

    [[nodiscard]] fge::RectFloat getGlobalBounds() const override;
    [[nodiscard]] fge::RectFloat getLocalBounds() const override;

    void close();

private:
    struct FishEntry
    {
        fge::ObjSprite _sprite;
        fge::ObjText _textName;
        fge::ObjText _textAttributes;
    };

    fge::ObjSprite g_book;
    fge::DeclareChild<fge::ObjButton> g_buttonNextPage{this};
    fge::DeclareChild<fge::ObjButton> g_buttonLastPage{this};
    fge::DeclareChild<fge::ObjButton> g_buttonClose{this};
    std::vector<FishEntry> g_fishEntries;
    std::size_t g_currentPage = 0;
    std::size_t g_maxPage = 0;
};

class FishCollectionIcon : public fge::Object, public fge::Subscriber
{
public:
    FishCollectionIcon() = default;
    ~FishCollectionIcon() override = default;

    FGE_OBJ_UPDATE_DECLARE
    FGE_OBJ_DRAW_DECLARE

    void first(fge::Scene& scene) override;

    void callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) override;

    char const* getClassName() const override;
    char const* getReadableClassName() const override;

    [[nodiscard]] fge::RectFloat getGlobalBounds() const override;
    [[nodiscard]] fge::RectFloat getLocalBounds() const override;

private:
    fge::DeclareChild<fge::ObjButton> g_button{this};
    fge::DeclareChild<fge::ObjText> g_text{this};
    enum class States
    {
        IDLE_HIDDEN,
        SHOWING,
        IDLE_SHOWN,
        HIDING
    } g_state = States::SHOWING;
    float g_time = 0.0f;
};

class PlayerCoinIndicator : public fge::Object, public fge::Subscriber
{
public:
    PlayerCoinIndicator() = default;
    ~PlayerCoinIndicator() override = default;

    FGE_OBJ_UPDATE_DECLARE
    FGE_OBJ_DRAW_DECLARE

    void first(fge::Scene& scene) override;

    void callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) override;

    char const* getClassName() const override;
    char const* getReadableClassName() const override;

    [[nodiscard]] fge::RectFloat getGlobalBounds() const override;
    [[nodiscard]] fge::RectFloat getLocalBounds() const override;

private:
    fge::DeclareChild<fge::ObjSprite> g_sprite{this};
    fge::DeclareChild<fge::ObjText> g_text{this};
    enum class States
    {
        IDLE_HIDDEN,
        SHOWING,
        IDLE_SHOWN,
        HIDING
    } g_state = States::SHOWING;
    float g_time = 0.0f;
};
