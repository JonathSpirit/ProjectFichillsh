#include "game.hpp"
#include "../share/player.hpp"
#include "FastEngine/C_random.hpp"
#include "FastEngine/accessor/C_audio.hpp"
#include "FastEngine/manager/audio_manager.hpp"

#if F_MINIGAME_DEBUG_SHOW_GRAPHS == 1
    #include "FastEngine/extensions/C_objChart.hpp"
    #include "FastEngine/object/C_objWindow.hpp"
#endif

#include "fish.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

//GameHandler

GameHandler::GameHandler(fge::Scene& scene, fge::net::ClientSideNetUdp& network) :
        g_scene(&scene),
        g_network(&network)
{
#if F_TESTING_MINIGAME == 1
    this->g_fishCountDown = 1.0f;
#else
    this->g_fishCountDown = fge::_random.range(F_GAME_FISH_COUNTDOWN_MIN, F_GAME_FISH_COUNTDOWN_MAX);
#endif
}
GameHandler::~GameHandler()
{
    b2DestroyWorld(this->g_bworld);
}

void GameHandler::createWorld()
{
    b2WorldDef worldDef = b2DefaultWorldDef();
    worldDef.gravity = {0.0f, 0.0f};
    this->g_bworld = b2CreateWorld(&worldDef);
}
b2WorldId GameHandler::getWorld() const
{
    return this->g_bworld;
}
void GameHandler::pushStaticCollider(fge::RectFloat const& rect)
{
    b2BodyDef groundBodyDef = b2DefaultBodyDef();

    auto const position = rect.getPosition() + rect.getSize() / 2.0f;
    groundBodyDef.position = {position.x, position.y};
    groundBodyDef.type = b2_staticBody;

    b2BodyId bodyId = b2CreateBody(this->g_bworld, &groundBodyDef);

    b2Polygon groundBox = b2MakeBox(rect._width / 2.0f, rect._height / 2.0f);

    b2ShapeDef groundShapeDef = b2DefaultShapeDef();
    b2CreatePolygonShape(bodyId, &groundShapeDef, &groundBox);
}
void GameHandler::updateWorld(fge::DeltaTime const& deltaTime)
{
    // Fixed timestep with interpolation, see https://gafferongames.com/post/fix_your_timestep/
    // The simulation always advances by F_PHYSICS_TIMESTEP, whatever the framerate is.
    // The remaining time (accumulator) is used to interpolate the rendered state between
    // the previous and the current physics state.
    auto frameTime = fge::DurationToSecondFloat(deltaTime);

    // Avoid the "spiral of death" when a frame takes too long (breakpoint, window drag, loading...)
    frameTime = std::min(frameTime, F_PHYSICS_MAX_FRAME_TIME);

    this->g_physicsAccumulator += frameTime;

    auto* player = this->getPlayer();

    while (this->g_physicsAccumulator >= F_PHYSICS_TIMESTEP)
    {
        if (player != nullptr)
        {
            player->savePhysicsState();
        }
        b2World_Step(this->g_bworld, F_PHYSICS_TIMESTEP, F_PHYSICS_SUBSTEP_COUNT);
        this->g_physicsAccumulator -= F_PHYSICS_TIMESTEP;
    }

    if (player != nullptr)
    {
        float const alpha = this->g_physicsAccumulator / F_PHYSICS_TIMESTEP;
        player->interpolatePhysicsState(alpha);
    }
}

Player* GameHandler::getPlayer() const
{
    if (auto player = this->g_scene->getFirstObj_ByTag("player"))
    { //Should be always valid
        return player->getObject<Player>();
    }
    return nullptr;
}
fge::Scene& GameHandler::getScene() const
{
    return *this->g_scene;
}

void GameHandler::update(fge::DeltaTime const& deltaTime)
{
    this->updateWorld(deltaTime);

    this->g_checkTime += deltaTime;
    if (this->g_checkTime >= std::chrono::milliseconds(F_GAME_CHECK_TIME_MS))
    {
        auto player = this->getPlayer();

        if (player->isFishing())
        {
            if (--this->g_fishCountDown == 0)
            {
#if F_TESTING_MINIGAME == 1
                this->g_fishCountDown = 1.0f;
#else
                this->g_fishCountDown = fge::_random.range(F_GAME_FISH_COUNTDOWN_MIN, F_GAME_FISH_COUNTDOWN_MAX);
#endif
                this->g_scene->newObject<Minigame>({FGE_SCENE_PLAN_HIGH_TOP + 1});
            }
        }

        this->g_checkTime = std::chrono::milliseconds(0);
    }
}

void GameHandler::pushCaughtFishEvent(std::string const& fishName) const
{
    auto& packet = this->g_network->startComplexReturnEvent(static_cast<uint16_t>(StatEvents::CAUGHT_FISH));
    packet->packet() << fishName;
    this->g_network->endReturnEvent();
}
void GameHandler::pushChatEvent(std::string const& chat) const
{
    if (chat.size() > F_NET_CHAT_MAX_SIZE)
    {
        return;
    }

    auto& packet = this->g_network->startComplexReturnEvent(static_cast<uint16_t>(StatEvents::PLAYER_CHAT));
    packet->packet() << chat;
    this->g_network->endReturnEvent();
}

bool GameHandler::loadPlayerCollectionFromFile()
{
    this->g_fishPlayerCollection.clear();

    nlohmann::json jsonFish;
    if (!fge::LoadJsonFromFile(F_COLLECTION_FILE, jsonFish))
    {
        return false;
    }

    for (auto const& [name, instance]: jsonFish.items())
    {
        if (name == "money")
        {
            //TODO: separate into an json array instead
            continue;
        }

        auto const fishInstance = instance.get<FishInstance>();
        this->g_fishPlayerCollection[name] = fishInstance;
        if (name != fishInstance._name)
        {
            return false;
        }
    }

    this->g_money = jsonFish.value("money", 0.0f);
    this->_onMoneyChange.call(this->g_money);

    return true;
}
void GameHandler::savePlayerCollectionToFile() const
{
    nlohmann::json jsonFish;

    for (auto const& [name, instance]: this->g_fishPlayerCollection)
    {
        jsonFish[name] = instance;
    }

    jsonFish["money"] = this->g_money;

    fge::SaveJsonToFile(F_COLLECTION_FILE, jsonFish);
}
GameHandler::FishCollectionData const& GameHandler::getFishPlayerCollection() const
{
    return this->g_fishPlayerCollection;
}
GameHandler::NewRecords_t GameHandler::addFishToPlayerCollection(FishInstance const& fish)
{
    this->g_caughtFishes.push_back(fish);

    auto const it = this->g_fishPlayerCollection.find(fish._name);
    if (it == this->g_fishPlayerCollection.end())
    {
        this->g_fishPlayerCollection.emplace(fish._name, fish);
        this->savePlayerCollectionToFile();
        return RECORD_ALL;
    }

    NewRecords_t newRecords = RECORD_NONE;
    if (fish._length > it->second._length)
    {
        //New record for length
        it->second._length = fish._length;
        newRecords |= RECORD_LENGTH;
    }

    if (fish._weight > it->second._weight)
    {
        //New record for weight
        it->second._weight = fish._weight;
        newRecords |= RECORD_WEIGHT;
    }

    if (fish._starCount > it->second._starCount)
    {
        //New record for star count
        it->second._starCount = fish._starCount;
        newRecords |= RECORD_STARS;
    }

    if (newRecords != RECORD_NONE)
    {
        this->savePlayerCollectionToFile();
    }
    return newRecords;
}

void GameHandler::sellAllFishes(fge::Vector2f const& sellerPosition)
{
    float time = 0.0f;
    auto const startPosition = this->getPlayer()->getPosition();

    for (auto const& instance: this->g_caughtFishes)
    {
        this->g_scene->newObject<SellingFish>(instance, startPosition, time, sellerPosition);
        time += 0.2f;
    }
    this->g_caughtFishes.clear();
}
void GameHandler::addMoney(float money)
{
    this->g_money += money;
    this->_onMoneyChange.call(this->g_money);
}
float GameHandler::getMoney() const
{
    return this->g_money;
}

void GameHandler::openPlayerCollection()
{
    if (this->isPlayerCollectionOpen())
    {
        return;
    }

    auto player = this->getPlayer();
    if (player->getState() != Player::States::WALKING)
    {
        return;
    }
    player->setState(Player::States::IDLE);

    this->g_scene->newObject<FishCollection>({FGE_SCENE_PLAN_HIGH_TOP + 1});
}
void GameHandler::closePlayerCollection()
{
    auto collection = this->g_scene->getFirstObj_ByClass("FISH_COLLECTION");
    if (!collection)
    {
        return;
    }
    collection->getObject<FishCollection>()->close();
}
bool GameHandler::isPlayerCollectionOpen() const
{
    return this->g_scene->getFirstObj_ByClass("FISH_COLLECTION") != nullptr;
}

std::unique_ptr<GameHandler> gGameHandler;

//Fish trajectory generation

namespace
{

//Parameters of the fish movement, all derived from the normalized difficulty [0, 1]
struct FishMotionParams
{
    float _maxVelocity;     //Maximum speed of the target movement (without the drift)
    float _maxAcceleration; //Maximum acceleration of the target movement (without the drift)
    float _pauseMin;        //Minimum pause between 2 movements
    float _pauseMax;        //Maximum pause between 2 movements
    float _jumpMin;         //Minimum distance of a movement
    float _jumpMax;         //Maximum distance of a movement
    float _speedRatioMin;   //A movement use a random speed between _speedRatioMin*_maxVelocity and _maxVelocity
    float _feintRate;       //Average number of direction change per second while moving
};

inline float ApproachValue(float current, float target, float maxStep)
{
    if (current < target)
    {
        return std::min(current + maxStep, target);
    }
    return std::max(current - maxStep, target);
}

//Pick a new target from the current position, respecting the jump distance and the bounds
float PickFishTarget(float position, FishMotionParams const& params, float lower, float upper)
{
    float const roomUp = upper - position;
    float const roomDown = position - lower;

    bool goUp = fge::_random.range(0, 1) == 1;
    if (goUp && roomUp < params._jumpMin && roomDown > roomUp)
    {
        goUp = false;
    }
    else if (!goUp && roomDown < params._jumpMin && roomUp > roomDown)
    {
        goUp = true;
    }

    float const room = goUp ? roomUp : roomDown;
    float const maxJump = std::min(params._jumpMax, room);
    float const minJump = std::min(params._jumpMin, maxJump);
    float const jump = fge::_random.range(minJump, maxJump);

    return std::clamp(goUp ? position + jump : position - jump, lower, upper);
}

//Generate a trajectory that respect, by construction, the max velocity and acceleration.
//The fish move from target to target with pauses, and can change its direction while moving (feint).
fge::SignalF GenerateFishMotion(FishMotionParams const& params,
                                float lower,
                                float upper,
                                float startPause,
                                float duration,
                                float sampleInterval)
{
    auto const count = static_cast<std::size_t>(std::ceil(duration / sampleInterval)) + 1;

    fge::SignalF signal;
    signal.reserve(count);

    float const maxVelocityStep = params._maxAcceleration * sampleInterval;
    float position = std::clamp(0.0f, lower, upper);
    float velocity = 0.0f;
    float target = position;
    float speedLimit = 0.0f;
    float pause = startPause;
    bool moving = false;

    for (std::size_t i = 0; i < count; ++i)
    {
        signal.addSample(static_cast<float>(i) * sampleInterval, position);

        if (!moving)
        {
            velocity = ApproachValue(velocity, 0.0f, maxVelocityStep);
            pause -= sampleInterval;
            if (pause <= 0.0f && velocity == 0.0f)
            {
                target = PickFishTarget(position, params, lower, upper);
                speedLimit = params._maxVelocity * fge::_random.range(params._speedRatioMin, 1.0f);
                moving = true;
            }
        }
        else
        {
            //Feint: change the target while moving, the acceleration limit is still respected
            if (fge::_random.range(0.0f, 1.0f) < params._feintRate * sampleInterval)
            {
                target = PickFishTarget(position, params, lower, upper);
            }

            float const distance = target - position;

            if (std::abs(distance) < 1.0f && std::abs(velocity) <= maxVelocityStep)
            { //Target reached
                velocity = 0.0f;
                moving = false;
                pause = fge::_random.range(params._pauseMin, params._pauseMax);
            }
            else
            {
                //Desired velocity: the max speed, reduced in order to be able to brake before the target.
                //The braking speed is computed for discrete steps (velocity reduced by maxVelocityStep per sample),
                //so the fish never overshoot its target.
                float const brakingSteps =
                        (std::sqrt(1.0f + 8.0f * std::abs(distance) / (sampleInterval * maxVelocityStep)) - 1.0f) /
                        2.0f;
                float const brakingSpeed = brakingSteps * maxVelocityStep;
                float const desiredVelocity = std::copysign(std::min(speedLimit, brakingSpeed), distance);

                velocity = ApproachValue(velocity, desiredVelocity, maxVelocityStep);
            }
        }

        position = std::clamp(position + velocity * sampleInterval, lower, upper);
    }

    return signal;
}

//Build the full fish trajectory from the normalized difficulty [0, 1].
//The fish velocity and acceleration never exceed a ratio of the slider capacity (see F_MINIGAME_FISH_*_RATIO_*),
//so the trajectory is always followable, and nothing has to be limited/scaled afterward.
fge::SignalF GenerateFishTrajectory(float difficultyRatio,
                                    float gaugeHalfSize,
                                    fge::SignalGeneratorF& driftGenerator,
                                    fge::SignalF* motionOnly = nullptr)
{
    float const d = std::clamp(difficultyRatio, 0.0f, 1.0f);
    float const gaugeSize = gaugeHalfSize * 2.0f;
    float const twoPi = 2.0f * static_cast<float>(FGE_MATH_PI);

    //Total budget of the fish
    float const maxVelocity = F_MINIGAME_SLIDER_MAX_VELOCITY *
                              std::lerp(F_MINIGAME_FISH_VELOCITY_RATIO_MIN, F_MINIGAME_FISH_VELOCITY_RATIO_MAX, d);
    float const maxAcceleration = F_MINIGAME_SLIDER_ACCELERATION * std::lerp(F_MINIGAME_FISH_ACCELERATION_RATIO_MIN,
                                                                             F_MINIGAME_FISH_ACCELERATION_RATIO_MAX, d);

    //Drift: some slow sinus from the signal generator, so the fish is never completely static.
    //Its worst case velocity/acceleration are reserved from the budget.
    float const driftOmegaMax = twoPi * F_MINIGAME_DRIFT_FREQ_MAX;
    float const driftAmplitude =
            std::min({std::lerp(F_MINIGAME_DRIFT_AMPLITUDE_MIN, F_MINIGAME_DRIFT_AMPLITUDE_MAX, d),
                      F_MINIGAME_DRIFT_BUDGET_RATIO * maxVelocity / driftOmegaMax,
                      F_MINIGAME_DRIFT_BUDGET_RATIO * maxAcceleration / (driftOmegaMax * driftOmegaMax)});

    auto const driftQuantity = static_cast<std::size_t>(
            std::round(std::lerp(F_MINIGAME_SINUS_QUANTITY_MIN, F_MINIGAME_SINUS_QUANTITY_MAX, d)));

    std::vector<float> driftWeights(driftQuantity);
    float driftWeightsSum = 0.0f;
    for (auto& weight: driftWeights)
    {
        weight = fge::_random.range(0.5f, 1.0f);
        driftWeightsSum += weight;
    }

    driftGenerator.clearWaves();
    float driftVelocity = 0.0f;
    float driftAcceleration = 0.0f;
    for (std::size_t i = 0; i < driftQuantity; ++i)
    {
        float const amplitude = driftAmplitude * driftWeights[i] / driftWeightsSum;
        float const frequency = fge::_random.range(F_MINIGAME_DRIFT_FREQ_MIN, F_MINIGAME_DRIFT_FREQ_MAX);
        float const phase = fge::_random.range(0.0f, 360.0f);
        float const omega = twoPi * frequency;

        driftVelocity += omega * amplitude;
        driftAcceleration += omega * omega * amplitude;

        driftGenerator.addWave(fge::SignalGeneratorF::Wave{fge::SignalGeneratorF::WaveTypes::WAVE_SINUSOID, amplitude,
                                                           frequency, phase, 0.5f, 0.0f});
    }

    //Target movement, it gets the remaining budget
    FishMotionParams params{};
    params._maxVelocity = maxVelocity - driftVelocity;
    params._maxAcceleration = maxAcceleration - driftAcceleration;
    params._pauseMin = std::lerp(F_MINIGAME_FISH_PAUSE_MIN_EASY, F_MINIGAME_FISH_PAUSE_MIN_HARD, d);
    params._pauseMax = std::lerp(F_MINIGAME_FISH_PAUSE_MAX_EASY, F_MINIGAME_FISH_PAUSE_MAX_HARD, d);
    params._jumpMin = gaugeSize * std::lerp(F_MINIGAME_FISH_JUMP_MIN_EASY, F_MINIGAME_FISH_JUMP_MIN_HARD, d);
    params._jumpMax = gaugeSize * std::lerp(F_MINIGAME_FISH_JUMP_MAX_EASY, F_MINIGAME_FISH_JUMP_MAX_HARD, d);
    params._speedRatioMin = std::lerp(F_MINIGAME_FISH_SPEED_RATIO_MIN_EASY, F_MINIGAME_FISH_SPEED_RATIO_MIN_HARD, d);
    params._feintRate = std::lerp(F_MINIGAME_FISH_FEINT_RATE_EASY, F_MINIGAME_FISH_FEINT_RATE_HARD, d);

    std::cout << "Fish motion: difficulty " << d << " velocity " << params._maxVelocity << " (+drift " << driftVelocity
              << ") acceleration " << params._maxAcceleration << " (+drift " << driftAcceleration
              << ") drift amplitude " << driftAmplitude << " (" << driftQuantity << " waves)" << std::endl;

    //The drift amplitude is kept as a margin so the final trajectory never leaves the gauge
    auto const motion =
            GenerateFishMotion(params, -gaugeHalfSize + driftAmplitude, gaugeHalfSize - driftAmplitude,
                               F_MINIGAME_FISH_START_PAUSE, F_MINIGAME_TIME_MAX * 2.0f, F_MINIGAME_TIME_DELTA);

    fge::SignalF trajectory;
    trajectory.reserve(motion.getSamples().size());
    for (auto const& sample: motion.getSamples())
    {
        trajectory.addSample(sample.x, sample.y + driftGenerator.getValue(sample.x));
    }

    if (motionOnly != nullptr)
    {
        *motionOnly = fge::SignalF{motion};
    }
    return trajectory;
}

} // namespace

//Minigame

FGE_OBJ_UPDATE_BODY(Minigame)
{
    auto const delta = fge::DurationToSecondFloat(deltaTime);
    this->g_currentTime += delta;

    switch (this->g_state)
    {
    case States::POPPING_KEY:
        this->g_keyToPress.setScale(fge::ReachValue(this->g_keyToPress.getScale().x, 0.3f, 2.0f, delta));
        if (this->g_keyToPress.getScale().x >= 0.3f)
        {
            this->g_currentTime = 0.0f;
            fge::vulkan::GetActiveContext().startTextInput();
            this->g_state = States::WAITING_INPUT;
        }
        return;
    case States::WAITING_INPUT:
    {
        auto const newAngle = fge::ConvertRange(this->g_currentTime, 0.0f, F_MINIGAME_WAITING_KEY_TIME, 0.0f, 360.0f);
        this->g_keyToPressSurface.addUnfilledHollowCircle(
                32, 32, 0.0f, newAngle, 20, 32, fge::Surface::AngleDirections::CounterClockwise, {140, 140, 140, 200});
        this->g_keyToPressTexture->update(this->g_keyToPressSurface.get(), {0, 0});

        if (event.getKeyUnicode() == this->g_unicodeKeyToPress)
        {
            this->g_currentTime = 0.0f;
            this->g_state = States::FISH_TIME;
            fge::vulkan::GetActiveContext().stopTextInput();
            fge::Audio("jingle").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 1.0f, true);
            return;
        }

        if (this->g_currentTime >= F_MINIGAME_WAITING_KEY_TIME)
        { //Failed
            scene.delUpdatedObject();
            fge::vulkan::GetActiveContext().stopTextInput();
            fge::Audio("loose_fish").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 1.0f, true);
            return;
        }
    }
        return;
    case States::FISH_TIME:
        this->g_fishTime.setScale(
                (std::sinf(2.0f * static_cast<float>(FGE_MATH_PI) * 0.7f * this->g_currentTime) + 1.0f) / 2.0f);
        if (this->g_currentTime >= 1.0f / (0.7f * static_cast<float>(FGE_MATH_PI) / 2.0f))
        {
            this->g_currentTime = 0.0f;
            this->g_state = States::GAMING;
        }
        return;
    case States::GAMING:
        break;
    }

    //Update slider
    if (event.isKeyPressed(SDLK_W))
    {
        this->g_sliderVelocity = std::clamp<float>(this->g_sliderVelocity - F_MINIGAME_SLIDER_ACCELERATION * delta,
                                                   -F_MINIGAME_SLIDER_MAX_VELOCITY, F_MINIGAME_SLIDER_MAX_VELOCITY);
    }
    else if (event.isKeyPressed(SDLK_S))
    {
        this->g_sliderVelocity = std::clamp<float>(this->g_sliderVelocity + F_MINIGAME_SLIDER_ACCELERATION * delta,
                                                   -F_MINIGAME_SLIDER_MAX_VELOCITY, F_MINIGAME_SLIDER_MAX_VELOCITY);
    }
    else
    {
        this->g_sliderVelocity =
                std::clamp<float>(this->g_sliderVelocity + F_MINIGAME_SLIDER_FRICTION * delta *
                                                                   (this->g_sliderVelocity > 0.0f ? -1.0f : 1.0f),
                                  -F_MINIGAME_SLIDER_MAX_VELOCITY, F_MINIGAME_SLIDER_MAX_VELOCITY);
    }

    this->g_gaugeSlider.move({0.0f, this->g_sliderVelocity * delta});
    if (this->g_gaugeSlider.getPosition().y < this->g_gauge.getPosition().y - this->g_gauge.getSize().y / 2.0f)
    {
        this->g_gaugeSlider.setPosition({this->g_gaugeSlider.getPosition().x,
                                         this->g_gauge.getPosition().y - this->g_gauge.getSize().y / 2.0f});
        this->g_sliderVelocity = 0.0f;
    }
    else if (this->g_gaugeSlider.getPosition().y > this->g_gauge.getPosition().y + this->g_gauge.getSize().y / 2.0f)
    {
        this->g_gaugeSlider.setPosition({this->g_gaugeSlider.getPosition().x,
                                         this->g_gauge.getPosition().y + this->g_gauge.getSize().y / 2.0f});
        this->g_sliderVelocity = 0.0f;
    }

    //Check if fish is inside the gauge slider
    auto const sliderBounds = this->g_gaugeSlider.getGlobalBounds();
    auto fishBounds = this->g_fish.getGlobalBounds();
    fishBounds._y += fishBounds._height / 4.0f;
    fishBounds._height /= 2.0f;
    float posXeffect = 0.0f;
    bool caughting = false;
    if (auto rect = sliderBounds.findIntersection(fishBounds))
    {
        if (rect->getSize().y >= fishBounds.getSize().y - 0.02f)
        { //Fish is inside the slider
            posXeffect = fge::_random.range(-2.0f, 2.0f);
            caughting = true;
        }
    }

    if (!caughting)
    { //Loosing life
        for (std::size_t i = 0; i < this->g_hearts.size(); ++i)
        {
            auto& heart = this->g_hearts[i];
            if (heart.getScale().x > 0.0f)
            {
                heart.scale(1.0f - F_MINIGAME_LOOSING_HEARTS_SPEED * delta);
                if (heart.getScale().x <= 0.1f)
                { //Loosing a heart
                    heart.setScale(0.0f);
                    fge::Audio("loose_fish").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 1.0f, true);
                    if (i == this->g_hearts.size() - 1)
                    { //Lost the last heart
                        scene.delUpdatedObject();
                        fge::Audio("loose_fish").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 1.0f, true);
                        return;
                    }
                }
                break;
            }
        }
    }
    else
    { //Fish loosing time
        this->g_fishRemainingTime -= delta;
        if (this->g_fishRemainingTime <= 0.0f)
        {
            fge::Audio("victory_fish").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 1.0f, true);

            auto const result = gGameHandler->addFishToPlayerCollection(this->g_fishReward);

            scene.newObject<FishAward>({FGE_SCENE_PLAN_HIGH_TOP + 2}, this->g_fishReward, result);
            gGameHandler->pushCaughtFishEvent(this->g_fishReward._name);

            scene.delUpdatedObject();
            return;
        }
    }

    //Update fish position
    auto const posy = this->g_fishTrajectory.getValue(this->g_currentTime);
    this->g_fish.setPosition({this->g_gauge.getPosition().x + posXeffect, posy});
}

FGE_OBJ_DRAW_BODY(Minigame)
{
    switch (this->g_state)
    {
    case States::POPPING_KEY:
        this->g_keyToPress.draw(target, states);
        return;
    case States::WAITING_INPUT:
        this->g_keyToPressCircle.draw(target, states);
        this->g_keyToPress.draw(target, states);
        return;
    case States::FISH_TIME:
        this->g_fishTime.draw(target, states);
        return;
    case States::GAMING:
        break;
    }

    auto copyStates = states.copy();
    copyStates._resTransform.set(target.requestGlobalTransform(*this, copyStates._resTransform));

    auto const viewBackup = target.getView();
    target.setView(target.getDefaultView());

    this->g_frame.draw(target, copyStates);
    this->g_gauge.draw(target, copyStates);
    this->g_gaugeSlider.draw(target, copyStates);
    this->g_fish.draw(target, copyStates);

    for (auto const& heart: this->g_hearts)
    {
        heart.draw(target, copyStates);
    }

    target.setView(viewBackup);
}

void Minigame::first(fge::Scene& scene)
{
    this->_drawMode = DrawModes::DRAW_ALWAYS_DRAWN;

    this->g_currentTime = 0.0f;

    this->g_gauge.setSize({20.0f, 200.0f});
    this->g_gauge.setFillColor(fge::Color::Transparent);
    this->g_gauge.setOutlineColor(fge::Color::Black);
    this->g_gauge.setOutlineThickness(1.0f);
    this->g_gauge.centerOriginFromLocalBounds();

    this->g_gaugeSlider.setSize({20.0f, 50.0f});
    this->g_gaugeSlider.setFillColor(fge::Color::Green);
    this->g_gaugeSlider.centerOriginFromLocalBounds();

    this->g_frame.setTexture("fishingFrame");
    this->g_frame.scale(5.0f);
    this->g_frame.centerOriginFromLocalBounds();

    this->g_fish.setTexture("fishingIcon");
    this->g_fish.centerOriginFromLocalBounds();

    this->g_fishTime.setTexture("fishTime");
    this->g_fishTime.centerOriginFromLocalBounds();
    this->g_fishTime.setPosition(gGameHandler->getPlayer()->getPosition());
    this->g_fishTime.setScale(0.0f);

    this->g_unicodeKeyToPress = fge::_random.range<uint32_t>(U'a', U'z');

    this->g_keyToPress.setFont("default");
    this->g_keyToPress.setCharacterSize(48);
    tiny_utf8::string str;
    str += this->g_unicodeKeyToPress - 32;
    this->g_keyToPress.setString(std::move(str));
    this->g_keyToPress.setFillColor(fge::Color::White);
    this->g_keyToPress.setOutlineColor(fge::Color::Black);
    this->g_keyToPress.setOutlineThickness(1.0f);
    this->g_keyToPress.centerOriginFromLocalBounds();
    this->g_keyToPress.setPosition(gGameHandler->getPlayer()->getPosition());
    this->g_keyToPress.setScale(0.0f);

    this->g_keyToPressSurface.create(64, 64, fge::Color::Transparent);
    this->g_keyToPressTexture = std::make_shared<fge::vulkan::TextureImage>(fge::vulkan::GetActiveContext());
    this->g_keyToPressTexture->create(this->g_keyToPressSurface.get());

    this->g_keyToPressCircle.setTexture(this->g_keyToPressTexture, true);
    this->g_keyToPressCircle.centerOriginFromLocalBounds();
    this->g_keyToPressCircle.setPosition(this->g_keyToPress.getPosition());
    this->g_keyToPressCircle.scale(0.2f);

    //Generate fish reward
    this->g_fishReward = gFishManager.generateRandomFish();
    auto const fish = gFishManager.getElement(this->g_fishReward._name);

    //Generate difficulty
    this->g_difficulty = F_MINIGAME_DIFFICULTY_START;
    switch (fish->_ptr->_rarity)
    {
    case FishData::Rarity::COMMON:
        this->g_difficulty += F_MINIGAME_DIFFICULTY_RARITY_COMMON;
        break;
    case FishData::Rarity::UNCOMMON:
        this->g_difficulty += F_MINIGAME_DIFFICULTY_RARITY_UNCOMMON;
        break;
    case FishData::Rarity::RARE:
        this->g_difficulty += F_MINIGAME_DIFFICULTY_RARITY_RARE;
        break;
    }
    this->g_difficulty += static_cast<float>(this->g_fishReward._starCount) * F_MINIGAME_DIFFICULTY_STAR_MULTIPLIER;
    this->g_difficulty += fge::_random.range(0.0f, F_MINIGAME_DIFFICULTY_RANDOM_VARIATION);

    //Setup hearts
    for (std::size_t i = 0; i < this->g_hearts.size(); ++i)
    {
        this->g_hearts[i].setTexture("hearts");
        this->g_hearts[i].setTextureRect({{0, 0}, {16, 16}});
        this->g_hearts[i].centerOriginFromLocalBounds();
        this->g_hearts[i].setPosition({-60.0f, -20.0f + 60.0f * static_cast<float>(i)});
        this->g_hearts[i].scale(7.0f);
    }

    this->g_fishRemainingTime = fge::ConvertRange(this->g_difficulty, F_MINIGAME_DIFFICULTY_START,
                                                  F_MINIGAME_DIFFICULTY_MAX, F_MINIGAME_TIME_MIN, F_MINIGAME_TIME_MAX);

    //Generate fish positions
    auto const difficultyRatio =
            fge::ConvertRange(this->g_difficulty, F_MINIGAME_DIFFICULTY_START, F_MINIGAME_DIFFICULTY_MAX, 0.0f, 1.0f);
    fge::SignalF origin; //Target movement only, without the drift (debug)
    this->g_fishTrajectory =
            GenerateFishTrajectory(difficultyRatio, this->g_gauge.getSize().y / 2.0f, this->g_signalGenerator, &origin);

#if F_MINIGAME_DEBUG_SHOW_GRAPHS == 1
    //Create a window containing a chart that fill it
    auto const createChart = [&](fge::Vector2f const& position, fge::Vector2f const& size, fge::Color color) {
        auto* objWindow = scene.newObject<fge::ObjWindow>({FGE_SCENE_PLAN_HIGH_TOP});
        objWindow->setTextureClose("close");
        objWindow->setTextureMinimize("minimize");
        objWindow->setTextureResize("resize");
        objWindow->setTexture("window");
        objWindow->setSize(size);
        objWindow->setPosition(position);
        objWindow->showExitButton(false);

        auto* objChart = objWindow->_windowScene.newObject<fge::ObjChartF>();
        objChart->setFont("default");
        objChart->setDynamicSize(
                {{0.0f, 0.0f}, {fge::DynamicSize::SizeModes::SIZE_AUTO, fge::DynamicSize::SizeModes::SIZE_AUTO}});
        objChart->setPointSize(3.0f);
        objChart->setDefaultPointColor(color);
        objChart->setLineColor(color);
        return objChart;
    };
#endif

#if F_MINIGAME_DEBUG_SHOW_GRAPHS == 1
    {
        fge::ObjectContainer container;
        scene.getAllObj_ByClass(FGE_OBJWINDOW_CLASSNAME, container);
        for (auto const& obj: container)
        {
            scene.delObject(obj->getSid());
        }
        auto const fishSpeed = this->g_fishTrajectory.derivative();
        auto const fishAcceleration = fishSpeed.derivative();

        auto* objChart = createChart({100.0f, 100.0f}, {600.0f, 400.0f}, fge::Color::Blue);
        objChart->setPoints(this->g_fishTrajectory.getSamples());

        objChart = createChart({110.0f, 110.0f}, {600.0f, 400.0f}, fge::Color::Red);
        objChart->setPoints(origin.getSamples());
        objChart = createChart({110.0f, 110.0f}, {600.0f, 400.0f}, fge::Color::Yellow);
        objChart->setPoints(fishAcceleration.getSamples());
        objChart = createChart({110.0f, 110.0f}, {600.0f, 400.0f}, fge::Color::Cyan);
        objChart->setPoints(fishSpeed.getSamples());
    }
#endif

    auto target = scene.getLinkedRenderTarget();
    this->setPosition({static_cast<float>(target->getSize().x) / 2.0f, static_cast<float>(target->getSize().y) / 2.0f});

    if (auto obj = scene.getFirstObj_ByTag("topMap"))
    {
        obj->getObject()->_drawMode = DrawModes::DRAW_ALWAYS_DRAWN;
    }
    auto player = gGameHandler->getPlayer();
    player->catchingFish();

    fge::Audio("fish_is_here").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 1.0f, true);
}
void Minigame::removed(fge::Scene& scene)
{
    if (auto obj = scene.getFirstObj_ByTag("topMap"))
    {
        obj->getObject()->_drawMode = DrawModes::DRAW_ALWAYS_HIDDEN;
    }
    if (auto player = gGameHandler->getPlayer())
    {
        player->endCatchingFish();
    }
}

void Minigame::callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) {}

char const* Minigame::getClassName() const
{
    return "FISH_MINIGAME";
}

char const* Minigame::getReadableClassName() const
{
    return "minigame";
}

fge::RectFloat Minigame::getGlobalBounds() const
{
    return Object::getGlobalBounds();
}

fge::RectFloat Minigame::getLocalBounds() const
{
    return Object::getLocalBounds();
}

//SellingFish

SellingFish::SellingFish(FishInstance const& instance,
                         fge::Vector2f const& startPosition,
                         float timeStart,
                         fge::Vector2f const& endPosition)
{
    this->g_fishInstance = instance;
    this->g_startPosition = startPosition;
    this->g_endPosition = endPosition + fge::_random.rangeVec2(-8.0f, 8.0f, -8.0f, 8.0f);
    this->g_timeStart = timeStart;

    auto const fish = gFishManager.getElement(this->g_fishInstance._name);
    this->g_fish.setTexture(fish->_ptr->_textureName);
    this->g_fish.setTextureRect(fish->_ptr->_textureRect);
    this->g_fish.scale(0.3f);
    this->g_fish.centerOriginFromLocalBounds();

    if (fge::_random.range<unsigned int>(0, 1) ? true : false)
    {
        this->g_fish.flipHorizontal();
    }

    this->setPosition(startPosition);

    this->g_fishValue = gFishManager.retrieveMoneyValue(this->g_fishInstance).value_or(0.0f);
}

void SellingFish::update(fge::RenderTarget& target,
                         fge::Event& event,
                         fge::DeltaTime const& deltaTime,
                         fge::Scene& scene)
{
    auto const delta = fge::DurationToSecondFloat(deltaTime);

    switch (this->g_state)
    {
    case States::IDLE_HIDDEN:
        this->g_time += delta;
        if (this->g_time >= this->g_timeStart)
        {
            this->g_state = States::MOVING;
            this->_drawMode = DrawModes::DRAW_DEFAULT;
        }
        break;
    case States::MOVING:
        this->setPosition(fge::ReachVector(this->getPosition(), this->g_endPosition, 60.0f, delta));
        if (this->getPosition() == this->g_endPosition)
        {
            this->g_alpha = std::numeric_limits<uint8_t>::max();
            this->g_state = States::HIDING;
        }
        break;
    case States::HIDING:
        this->g_alpha = fge::ReachValue<uint8_t>(this->g_alpha, 0, 1.0f, delta);
        this->g_fish.setColor(this->g_fish.getColor().setAlpha(this->g_alpha));
        if (this->g_alpha == 0)
        {
            this->g_moneyText.setFont("default");
            this->g_moneyText.setFillColor(fge::Color::Yellow);
            this->g_moneyText.setOutlineColor(fge::Color::Black);
            this->g_moneyText.setOutlineThickness(1);
            this->g_moneyText.setString("+" + fge::string::ToStr(this->g_fishValue, 0, false));
            this->g_moneyText.setScale(0.2f);
            this->g_moneyText.centerOriginFromLocalBounds();
            this->g_time = 0.0f;
            gGameHandler->addMoney(this->g_fishValue);
            fge::Audio("coin").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 1.0f, true);
            this->g_state = States::MONEY_TEXT;
        }
        break;
    case States::MONEY_TEXT:
        this->g_moneyText.move({0.0f, -1.0f * delta});
        this->g_time += delta;
        if (this->g_time >= 3.0f)
        {
            scene.delUpdatedObject();
        }
        break;
    }
}

void SellingFish::draw(fge::RenderTarget& target, fge::RenderStates const& states) const
{
    auto copyStates = states.copy();
    copyStates._resTransform.set(target.requestGlobalTransform(*this, copyStates._resTransform));

    if (this->g_state == States::MONEY_TEXT)
    {
        this->g_moneyText.draw(target, copyStates);
    }
    else
    {
        this->g_fish.draw(target, copyStates);
    }
}

void SellingFish::first(fge::Scene& scene)
{
    this->_drawMode = DrawModes::DRAW_ALWAYS_HIDDEN;
}

void SellingFish::callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) {}

char const* SellingFish::getClassName() const
{
    return "FISH_AWARD";
}

char const* SellingFish::getReadableClassName() const
{
    return "fish award";
}

fge::RectFloat SellingFish::getGlobalBounds() const
{
    return Object::getGlobalBounds();
}

fge::RectFloat SellingFish::getLocalBounds() const
{
    return Object::getLocalBounds();
}

//FishAward

FishAward::FishAward(FishInstance const& fishReward, GameHandler::NewRecords_t newRecords)
{
    this->g_newRecords = newRecords;
    this->g_fishReward = fishReward;

    auto const fish = gFishManager.getElement(this->g_fishReward._name);
    this->g_fish.setTexture(fish->_ptr->_textureName);
    this->g_fish.setTextureRect(fish->_ptr->_textureRect);
    this->g_fish.scale(20.0f);
    this->g_fish.centerOriginFromLocalBounds();
}

void FishAward::update(fge::RenderTarget& target, fge::Event& event, fge::DeltaTime const& deltaTime, fge::Scene& scene)
{
    auto const delta = fge::DurationToSecondFloat(deltaTime);
    this->g_currentTime += delta;
    auto sinus = std::sin(this->g_currentTime * 2.0f);
    this->g_fish.setRotation(sinus * 10.0f);

    this->setPosition(fge::ReachVector(this->getPosition(), this->g_positionGoal, 300.0f, delta));

    for (std::size_t i = 0; i < this->g_stars.getSpriteCount(); ++i)
    {
        float const value = 2.0f * std::sin((this->g_currentTime + 0.2f * static_cast<float>(i)) * 2.0f);

        auto& transformable = *this->g_stars.getTransformable(i);
        transformable.setOrigin({transformable.getOrigin().x, 8.0f + value});
    }

    if (this->g_currentTime >= 5.0f)
    { //Start to fade out
        auto const alphaFloat = static_cast<float>(this->g_fish.getColor()._a) - 0.5f * delta;
        uint8_t const alpha = alphaFloat < 0.0f ? 0 : static_cast<uint8_t>(alphaFloat);

        this->g_fish.setColor(this->g_fish.getColor().setAlpha(alpha));
        for (std::size_t i = 0; i < this->g_stars.getSpriteCount(); ++i)
        {
            this->g_stars.setColor(i, fge::Color(255, 255, 255, alpha));
        }
        this->g_text.setFillColor(this->g_text.getFillColor().setAlpha(alpha));
        this->g_text.setOutlineColor(this->g_text.getOutlineColor().setAlpha(alpha));
        this->g_textFishAttributes.setFillColor(this->g_textFishAttributes.getFillColor().setAlpha(alpha));
        this->g_textFishAttributes.setOutlineColor(this->g_textFishAttributes.getOutlineColor().setAlpha(alpha));
        this->g_newRecordsText.setFillColor(this->g_newRecordsText.getFillColor().setAlpha(alpha));
        this->g_newRecordsText.setOutlineColor(this->g_newRecordsText.getOutlineColor().setAlpha(alpha));
        this->g_newStarsRecordText.setFillColor(this->g_newStarsRecordText.getFillColor().setAlpha(alpha));
        this->g_newStarsRecordText.setOutlineColor(this->g_newStarsRecordText.getOutlineColor().setAlpha(alpha));

        if (this->g_fish.getColor()._a == 0)
        {
            scene.delUpdatedObject();
        }
    }
}

void FishAward::draw(fge::RenderTarget& target, fge::RenderStates const& states) const
{
    auto const backupView = target.getView();
    target.setView(target.getDefaultView());

    auto copyStates = states.copy();
    copyStates._resTransform.set(target.requestGlobalTransform(*this, copyStates._resTransform));

    this->g_fish.draw(target, copyStates);
    this->g_stars.draw(target, copyStates);
    this->g_text.draw(target, copyStates);
    this->g_textFishAttributes.draw(target, copyStates);
    this->g_newRecordsText.draw(target, copyStates);
    this->g_newStarsRecordText.draw(target, copyStates);

    target.setView(backupView);
}

void FishAward::first(fge::Scene& scene)
{
    this->_drawMode = DrawModes::DRAW_ALWAYS_DRAWN;

    auto target = scene.getLinkedRenderTarget();
    this->g_positionGoal = {static_cast<float>(target->getSize().x) / 2.0f,
                            static_cast<float>(target->getSize().y) / 2.0f};
    this->setPosition({this->g_positionGoal.x, static_cast<float>(target->getSize().y) * 1.2f});

    constexpr float starsInterval = 80.0f;
    fge::RectInt starsTextureRect{{0, 0}, {16, 16}};

    if (this->g_fishReward._starCount > 4)
    {
        starsTextureRect._y = 32;
    }
    else if (this->g_fishReward._starCount > 2)
    {
        starsTextureRect._y = 16;
    }

    auto const rarity = gFishManager.getElement(this->g_fishReward._name)->_ptr->_rarity;
    switch (rarity)
    {
    case FishData::Rarity::COMMON:
        starsTextureRect._x = 0;
        break;
    case FishData::Rarity::UNCOMMON:
        starsTextureRect._x = 16;
        break;
    case FishData::Rarity::RARE:
        starsTextureRect._x = 32;
        break;
    }

    this->g_stars.setTexture("stars");
    for (std::size_t i = 0; i < this->g_fishReward._starCount; ++i)
    {
        auto& transform = this->g_stars.addSprite(starsTextureRect);
        transform.move({starsInterval * static_cast<float>(i), 0.0f});
        transform.setOrigin({0.0f, 8.0f});
        transform.scale(5.0f);
    }
    this->g_stars.setPosition({-static_cast<float>(this->g_fishReward._starCount) * starsInterval * 0.5f, 120.0f});

    this->g_text.setFont("default");
    this->g_text.setCharacterSize(40);
    this->g_text.setFillColor(fge::Color::White);
    this->g_text.setOutlineColor(fge::Color::Black);
    this->g_text.setOutlineThickness(1.8f);

    this->g_text.setString("You caught a fish!\n   -> " + this->g_fish.getTexture().getName());
    this->g_text.centerOriginFromLocalBounds();
    this->g_text.setPosition({0.0f, 200.0f});

    this->g_textFishAttributes.setFont("default");
    this->g_textFishAttributes.setCharacterSize(30);
    this->g_textFishAttributes.setFillColor(fge::Color::White);
    this->g_textFishAttributes.setOutlineColor(fge::Color::Black);
    this->g_textFishAttributes.setOutlineThickness(1.0f);

    this->g_textFishAttributes.setString(std::format("Weight: {:.2f} g\t\tLength: {:.2f} cm",
                                                     this->g_fishReward._weight, this->g_fishReward._length));
    this->g_textFishAttributes.centerOriginFromLocalBounds();
    this->g_textFishAttributes.setPosition({0.0f, 250.0f});

    this->g_newRecordsText.setFont("default");
    this->g_newRecordsText.setCharacterSize(25);
    this->g_newRecordsText.setFillColor(fge::Color::Yellow);
    this->g_newRecordsText.setOutlineColor(fge::Color::Black);
    this->g_newRecordsText.setOutlineThickness(1.0f);

    tiny_utf8::string newRecordsStr;
    if ((this->g_newRecords & GameHandler::RECORD_WEIGHT) > 0)
    {
        newRecordsStr += "*new*";
    }
    if ((this->g_newRecords & GameHandler::RECORD_LENGTH) > 0)
    {
        newRecordsStr += "           *new*";
    }
    this->g_newRecordsText.setString(std::move(newRecordsStr));
    this->g_newRecordsText.centerOriginFromLocalBounds();
    this->g_newRecordsText.setPosition({0.0f, 270.0f});

    this->g_newStarsRecordText.setFont("default");
    this->g_newStarsRecordText.setCharacterSize(25);
    this->g_newStarsRecordText.setFillColor(fge::Color::Yellow);
    this->g_newStarsRecordText.setOutlineColor(fge::Color::Black);
    this->g_newStarsRecordText.setOutlineThickness(1.0f);
    if ((this->g_newRecords & GameHandler::RECORD_STARS) > 0)
    {
        this->g_newStarsRecordText.setString("*new*");
    }
    else
    {
        this->g_newStarsRecordText.setString("");
    }
    this->g_newStarsRecordText.setPosition(
            {static_cast<float>(this->g_fishReward._starCount) * starsInterval / 2.0f, 120.0f});
}

void FishAward::callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) {}

char const* FishAward::getClassName() const
{
    return "FISH_AWARD";
}

char const* FishAward::getReadableClassName() const
{
    return "fish award";
}

fge::RectFloat FishAward::getGlobalBounds() const
{
    return Object::getGlobalBounds();
}

fge::RectFloat FishAward::getLocalBounds() const
{
    return Object::getLocalBounds();
}

//MultiplayerFishAward

MultiplayerFishAward::MultiplayerFishAward(std::string const& fishName, fge::Vector2f const& position)
{
    auto const fish = gFishManager.getElement(fishName);
    this->g_fish.setTexture(fish->_ptr->_textureName);
    this->g_fish.setTextureRect(fish->_ptr->_textureRect);
    this->g_fish.scale(0.6f);
    this->g_fish.centerOriginFromLocalBounds();

    this->setPosition(position);
}

void MultiplayerFishAward::update(fge::RenderTarget& target,
                                  fge::Event& event,
                                  fge::DeltaTime const& deltaTime,
                                  fge::Scene& scene)
{
    auto const delta = fge::DurationToSecondFloat(deltaTime);
    this->g_currentTime += delta;
    auto sinus = std::sin(this->g_currentTime * 2.0f);
    this->g_fish.setRotation(sinus * 10.0f);

    this->setPosition(fge::ReachVector(this->getPosition(), this->g_positionGoal, 2.0f, delta));

    if (this->g_currentTime >= 5.0f)
    { //Start to fade out
        auto const alphaFloat = static_cast<float>(this->g_fish.getColor()._a) - 0.5f * delta;
        uint8_t const alpha = alphaFloat < 0.0f ? 0 : static_cast<uint8_t>(alphaFloat);

        this->g_fish.setColor(this->g_fish.getColor().setAlpha(alpha));
        this->g_text.setFillColor(this->g_text.getFillColor().setAlpha(alpha));
        this->g_text.setOutlineColor(this->g_text.getOutlineColor().setAlpha(alpha));

        if (this->g_fish.getColor()._a == 0)
        {
            scene.delUpdatedObject();
        }
    }
}

void MultiplayerFishAward::draw(fge::RenderTarget& target, fge::RenderStates const& states) const
{
    auto copyStates = states.copy();
    copyStates._resTransform.set(target.requestGlobalTransform(*this, copyStates._resTransform));

    this->g_fish.draw(target, copyStates);
    this->g_text.draw(target, copyStates);
}

void MultiplayerFishAward::first(fge::Scene& scene)
{
    this->_drawMode = DrawModes::DRAW_ALWAYS_DRAWN;

    this->g_positionGoal = this->getPosition() + fge::Vector2f{0.0f, -6.0f};

    this->g_text.setFont("default");
    this->g_text.setCharacterSize(40);
    this->g_text.scale(0.3f);
    this->g_text.setString(this->g_fish.getTexture().getName());
    this->g_text.setFillColor(fge::Color::White);
    this->g_text.setOutlineColor(fge::Color::Black);
    this->g_text.setOutlineThickness(1.0f);
    this->g_text.centerOriginFromLocalBounds();
    this->g_text.setPosition({0.0f, 8.0f});
}

void MultiplayerFishAward::callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr) {}

char const* MultiplayerFishAward::getClassName() const
{
    return "MFISH_AWARD";
}

char const* MultiplayerFishAward::getReadableClassName() const
{
    return "multiplayer fish award";
}

fge::RectFloat MultiplayerFishAward::getGlobalBounds() const
{
    return Object::getGlobalBounds();
}

fge::RectFloat MultiplayerFishAward::getLocalBounds() const
{
    return Object::getLocalBounds();
}

//FishCollection

FGE_OBJ_UPDATE_BODY(FishCollection) {}

FGE_OBJ_DRAW_BODY(FishCollection)
{
    auto const viewBackup = target.getView();
    target.setView(target.getDefaultView());

    auto copyStates = states.copy();
    copyStates._resTransform.set(target.requestGlobalTransform(*this, copyStates._resTransform));

    this->g_book.draw(target, copyStates);
    this->g_buttonNextPage->draw(target, copyStates);
    this->g_buttonLastPage->draw(target, copyStates);
    this->g_buttonClose->draw(target, copyStates);

    auto const startIndex = this->g_currentPage * (F_COLLECTION_MAX_COL * F_COLLECTION_MAX_ROW);
    auto const endIndex = startIndex + F_COLLECTION_MAX_COL * F_COLLECTION_MAX_ROW * 2;

    for (std::size_t i = startIndex; i < endIndex; ++i)
    {
        if (i >= this->g_fishEntries.size())
        {
            break;
        }

        auto const& entry = this->g_fishEntries[i];
        entry._sprite.draw(target, copyStates);
    }
    for (std::size_t i = startIndex; i < endIndex; ++i)
    {
        if (i >= this->g_fishEntries.size())
        {
            break;
        }

        auto const& entry = this->g_fishEntries[i];
        entry._textName.draw(target, copyStates);
        entry._textAttributes.draw(target, copyStates);
    }

    target.setView(viewBackup);
}

void FishCollection::first(fge::Scene& scene)
{
    this->_drawMode = DrawModes::DRAW_ALWAYS_DRAWN;

    auto const screenCenter = static_cast<fge::Vector2f>(scene.getLinkedRenderTarget()->getSize()) / 2.0f;

    this->g_book.setTexture("book_1");
    this->g_book.scale(14.0f);
    this->g_book.centerOriginFromLocalBounds();
    this->g_book.setPosition(screenCenter);

    this->g_buttonClose->setTexture("close_1");
    this->g_buttonClose->setPosition(screenCenter + fge::Vector2f{550.0f, -320.0f});
    this->g_buttonClose->scale(4.0f);
    this->g_buttonClose->ownViewExplicitlySetDefaultView(true);
    this->g_buttonClose->centerOriginFromLocalBounds();
    this->g_buttonClose->_onButtonPressed.addLambda([&](fge::ObjButton* button) { this->close(); });

    this->g_buttonNextPage->setTexture("arrows");
    this->g_buttonNextPage->setTextureOnRect({{16, 0}, {16, 16}});
    this->g_buttonNextPage->setTextureOffRect({{16, 0}, {16, 16}});
    this->g_buttonNextPage->setPosition(screenCenter + fge::Vector2f{560.0f, 170.0f});
    this->g_buttonNextPage->scale(5.0f);
    this->g_buttonNextPage->ownViewExplicitlySetDefaultView(true);
    this->g_buttonNextPage->centerOriginFromLocalBounds();
    this->g_buttonNextPage->_onButtonPressed.addLambda([&](fge::ObjButton* button) {
        if (this->g_currentPage + 2 >= this->g_maxPage)
        {
            return;
        }
        this->g_currentPage += 2;
    });

    this->g_buttonLastPage->setTexture("arrows");
    this->g_buttonLastPage->setTextureOnRect({{0, 0}, {16, 16}});
    this->g_buttonLastPage->setTextureOffRect({{0, 0}, {16, 16}});
    this->g_buttonLastPage->setPosition(screenCenter + fge::Vector2f{-560.0f, 170.0f});
    this->g_buttonLastPage->scale(5.0f);
    this->g_buttonLastPage->ownViewExplicitlySetDefaultView(true);
    this->g_buttonLastPage->centerOriginFromLocalBounds();
    this->g_buttonLastPage->_onButtonPressed.addLambda([&](fge::ObjButton* button) {
        this->g_currentPage -= std::min(this->g_currentPage, static_cast<std::size_t>(2));
    });

    auto const& fishCollection = gGameHandler->getFishPlayerCollection();
    std::size_t index = 0;
    bool leftPage = true;
    for (auto const& [name, instance]: fishCollection)
    {
        auto& entry = this->g_fishEntries.emplace_back();

        std::cout << "FishCollection: adding fish " << name << " at index " << index << std::endl;
        std::cout << "\tcol: " << (index % F_COLLECTION_MAX_COL) << " row: " << (index / F_COLLECTION_MAX_COL)
                  << std::endl;

        auto fishData = gFishManager.getElement(instance._name);

        fge::Vector2f positionOffset = {-450.0f, -240.0f};
        if (!leftPage)
        {
            positionOffset.x = 200.0f;
        }

        entry._sprite.setTexture(fishData->_ptr->_textureName);
        entry._sprite.setTextureRect(fishData->_ptr->_textureRect);
        entry._sprite.centerOriginFromLocalBounds();
        entry._sprite.scale(8.0f);
        entry._sprite.setPosition(screenCenter + positionOffset +
                                  fge::Vector2f{static_cast<float>(index % F_COLLECTION_MAX_COL) * 240.0f,
                                                static_cast<float>(index / F_COLLECTION_MAX_COL) * 150.0f});

        entry._textName.setString(instance._name);
        entry._textName.setFont("default");
        entry._textName.setCharacterSize(24);
        entry._textName.setFillColor(fge::Color::Black);
        entry._textName.setPosition(entry._sprite.getPosition() + fge::Vector2f{-70.0f, 30.0f});

        entry._textAttributes.setString(std::format("Length: {:.2f} cm\nWeight: {:.2f} g\nStars: {}", instance._length,
                                                    instance._weight, instance._starCount));
        entry._textAttributes.setFont("default");
        entry._textAttributes.setCharacterSize(24);
        entry._textAttributes.setFillColor(fge::Color::Black);
        entry._textAttributes.setPosition(entry._sprite.getPosition() + fge::Vector2f{-70.0f, 50.0f});

        ++index;

        if (index >= F_COLLECTION_MAX_COL * F_COLLECTION_MAX_ROW)
        {
            leftPage = !leftPage;
            index = 0;
        }
    }
    this->g_maxPage = fishCollection.size() / (F_COLLECTION_MAX_COL * F_COLLECTION_MAX_ROW);
    this->g_currentPage = 0;

    fge::Audio("book").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 0.5f, true);

    std::cout << "current: " << this->g_currentPage << " max: " << this->g_maxPage << std::endl;
}

void FishCollection::callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr)
{
    this->g_buttonNextPage->callbackRegister(event, guiElementHandlerPtr);
    this->g_buttonLastPage->callbackRegister(event, guiElementHandlerPtr);
    this->g_buttonClose->callbackRegister(event, guiElementHandlerPtr);
}

char const* FishCollection::getClassName() const
{
    return "FISH_COLLECTION";
}

char const* FishCollection::getReadableClassName() const
{
    return "fish player collection";
}

fge::RectFloat FishCollection::getGlobalBounds() const
{
    return Object::getGlobalBounds();
}

fge::RectFloat FishCollection::getLocalBounds() const
{
    return Object::getLocalBounds();
}

void FishCollection::close()
{
    if (auto const objectData = this->_myObjectData.lock())
    {
        gGameHandler->getPlayer()->setState(Player::States::WALKING);
        objectData->getScene()->delObject(objectData->getSid());
        fge::Audio("book_close").playAudio(FGE_AUDIO_AVAILABLE_TRACK, 0, 0.5f, true);
    }
}

//FishCollectionIcon

FGE_OBJ_UPDATE_BODY(FishCollectionIcon)
{
    float const delta = fge::DurationToSecondFloat(deltaTime);
    this->g_time += delta;

    switch (this->g_state)
    {
    case States::IDLE_HIDDEN:
        break;
    case States::SHOWING:
        this->setOrigin(fge::ReachVector(this->getOrigin(), {0.0f, 0.0f}, 300.0f, delta));
        if (this->g_time >= 1.0f)
        {
            this->g_time = 0.0f;
            this->g_state = States::IDLE_SHOWN;
        }
        break;
    case States::IDLE_SHOWN:
        if (this->g_time >= 3.0f)
        {
            this->g_time = 0.0f;
            this->g_state = States::HIDING;
        }
        break;
    case States::HIDING:
        this->setOrigin(
                fge::ReachVector(this->getOrigin(), {0.0f, 16.0f * this->g_button->getScale().x}, 300.0f, delta));
        if (this->g_time >= 1.0f)
        {
            this->g_time = 0.0f;
            this->g_state = States::IDLE_HIDDEN;
        }
        break;
    }
}

FGE_OBJ_DRAW_BODY(FishCollectionIcon)
{
    auto const viewBackup = target.getView();
    target.setView(target.getDefaultView());

    auto copyStates = states.copy();
    copyStates._resTransform.set(target.requestGlobalTransform(*this, copyStates._resTransform));

    this->g_button->draw(target, copyStates);
    this->g_text->draw(target, copyStates);

    target.setView(viewBackup);
}

void FishCollectionIcon::first(fge::Scene& scene)
{
    this->_drawMode = DrawModes::DRAW_ALWAYS_DRAWN;

    this->g_button->setTexture("book_3");
    this->g_button->scale(7.0f);
    this->g_button->ownViewExplicitlySetDefaultView(true);
    this->g_button->centerOriginFromLocalBounds();
    this->g_button->setColor(fge::Color::White.setAlpha(240));
    this->g_button->_onButtonPressed.addLambda([&](fge::ObjButton* button) {
        if (!gGameHandler->isPlayerCollectionOpen())
        {
            gGameHandler->openPlayerCollection();
        }
        else
        {
            gGameHandler->closePlayerCollection();
        }
    });
    this->g_button->setPriority(1);

    this->g_text->setFont("default");
    this->g_text->setCharacterSize(80);
    this->g_text->scale(1.2f);
    this->g_text->setFillColor(fge::Color::White.setAlpha(240));
    this->g_text->setOutlineColor(fge::Color::Black.setAlpha(240));
    this->g_text->setOutlineThickness(1.0f);
    this->g_text->setString("B");
    this->g_text->centerOriginFromLocalBounds();

    this->setAnchor(Anchor::Types::ANCHOR_UPRIGHT_CORNER,
                    {Anchor::Shifts::SHIFT_NEGATIVE_BOUNDS, Anchor::Shifts::SHIFT_NONE});
    this->updateAnchor();
    this->g_text->setPosition(this->g_button->getPosition() + fge::Vector2f{-20.0f, 20.0f});
}

void FishCollectionIcon::callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr)
{
    this->g_button->callbackRegister(event, guiElementHandlerPtr);

    guiElementHandlerPtr->_onGuiResized.addLambda([&](fge::GuiElementHandler const& gui, fge::Vector2f const& arg) {
        this->updateAnchor();
        this->setOrigin({0.0f, 0.0f});
        this->g_state = States::IDLE_SHOWN;
        this->g_time = 0.0f;
    }, this);

    event._onMouseMotion.addLambda([&](fge::Event const& evt, SDL_MouseMotionEvent const& arg) {
        if (gGameHandler->isPlayerCollectionOpen())
        {
            return;
        }

        if (this->g_state == States::HIDING || this->g_state == States::IDLE_HIDDEN)
        {
            this->g_state = States::SHOWING;
        }
        this->g_time = 0.0f;
    }, this);
}

char const* FishCollectionIcon::getClassName() const
{
    return "FISH_COLLECTION_ICON";
}

char const* FishCollectionIcon::getReadableClassName() const
{
    return "fish player collection icon";
}

fge::RectFloat FishCollectionIcon::getGlobalBounds() const
{
    return this->getTransform() * this->g_button->getGlobalBounds();
}

fge::RectFloat FishCollectionIcon::getLocalBounds() const
{
    return this->g_button->getLocalBounds();
}

//PlayerCoinIndicator

FGE_OBJ_UPDATE_BODY(PlayerCoinIndicator)
{
    float const delta = fge::DurationToSecondFloat(deltaTime);
    this->g_time += delta;

    switch (this->g_state)
    {
    case States::IDLE_HIDDEN:
        break;
    case States::SHOWING:
        this->setOrigin(fge::ReachVector(this->getOrigin(), {0.0f, 0.0f}, 300.0f, delta));
        if (this->g_time >= 1.0f)
        {
            this->g_time = 0.0f;
            this->g_state = States::IDLE_SHOWN;
        }
        break;
    case States::IDLE_SHOWN:
        if (this->g_time >= 3.0f)
        {
            this->g_time = 0.0f;
            this->g_state = States::HIDING;
        }
        break;
    case States::HIDING:
        this->setOrigin(
                fge::ReachVector(this->getOrigin(), {0.0f, 16.0f * this->g_sprite->getScale().y}, 300.0f, delta));
        if (this->g_time >= 1.0f)
        {
            this->g_time = 0.0f;
            this->g_state = States::IDLE_HIDDEN;
        }
        break;
    }
}

FGE_OBJ_DRAW_BODY(PlayerCoinIndicator)
{
    auto const viewBackup = target.getView();
    target.setView(target.getDefaultView());

    auto copyStates = states.copy();
    copyStates._resTransform.set(target.requestGlobalTransform(*this, copyStates._resTransform));

    this->g_sprite->draw(target, copyStates);
    this->g_text->draw(target, copyStates);

    target.setView(viewBackup);
}

void PlayerCoinIndicator::first(fge::Scene& scene)
{
    this->_drawMode = DrawModes::DRAW_ALWAYS_DRAWN;

    this->g_sprite->setTexture("money");
    this->g_sprite->setTextureRect(fge::RectInt{{16 * 7, 0}, {16, 16}});
    this->g_sprite->scale(4.0f);
    this->g_sprite->ownViewExplicitlySetDefaultView(true);
    this->g_sprite->centerOriginFromLocalBounds();
    this->g_sprite->setColor(fge::Color::White.setAlpha(220));

    this->g_text->setFont("default");
    this->g_text->setCharacterSize(80);
    this->g_text->scale(1.0f);
    this->g_text->setFillColor(fge::Color::Yellow.setAlpha(220));
    this->g_text->setOutlineColor(fge::Color::Black.setAlpha(220));
    this->g_text->setOutlineThickness(1.0f);
    this->g_text->setString(fge::string::ToStr(gGameHandler->getMoney(), 0, false));

    this->setAnchor(Anchor::Types::ANCHOR_UPLEFT_CORNER, {Anchor::Shifts::SHIFT_NONE, Anchor::Shifts::SHIFT_NONE});
    this->updateAnchor();
    this->g_text->setPosition(this->g_sprite->getPosition() + fge::Vector2f{40.0f, -60.0f});
}

void PlayerCoinIndicator::callbackRegister(fge::Event& event, fge::GuiElementHandler* guiElementHandlerPtr)
{
    guiElementHandlerPtr->_onGuiResized.addLambda([&](fge::GuiElementHandler const& gui, fge::Vector2f const& arg) {
        this->updateAnchor();
        this->setOrigin({0.0f, 0.0f});
        this->g_state = States::IDLE_SHOWN;
        this->g_time = 0.0f;
    }, this);

    event._onMouseMotion.addLambda([&](fge::Event const& evt, SDL_MouseMotionEvent const& arg) {
        if (gGameHandler->isPlayerCollectionOpen())
        {
            return;
        }

        if (this->g_state == States::HIDING || this->g_state == States::IDLE_HIDDEN)
        {
            this->g_state = States::SHOWING;
        }
        this->g_time = 0.0f;
    }, this);

    gGameHandler->_onMoneyChange.addLambda(
            [&](float money) { this->g_text->setString(fge::string::ToStr(money, 0, false)); }, this);
}

char const* PlayerCoinIndicator::getClassName() const
{
    return "FISH_COIN_INDICATOR";
}

char const* PlayerCoinIndicator::getReadableClassName() const
{
    return "fish coin indicator";
}

fge::RectFloat PlayerCoinIndicator::getGlobalBounds() const
{
    return this->getTransform() * this->g_sprite->getGlobalBounds();
}

fge::RectFloat PlayerCoinIndicator::getLocalBounds() const
{
    return this->g_sprite->getLocalBounds();
}