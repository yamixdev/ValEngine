#include "game/spike/spike_view.h"
#include "game/weapons/clip_pose.h"
#include "game/weapons/weapon_internal.h"
#include <cstring>
#include <utility>

namespace {
    constexpr float kScale = 1.25f;  // of the model, in PlantedBomb
    constexpr float kLetsGo = 5;  // how much of the defuse the model loses per second, once stopped
    constexpr float kEyes = 35;  // cm from the eyes to the image of who was killed by it: ours
    constexpr float kFullTurn = 1.5f;  // how fast the pulse of the model runs, over the time between two beeps

    struct Stage {
        float at;  // seconds since it was planted
        const char* effect;
    };
    // FXC_Bomb_Ticking_Effects: each one takes the place of the one before
    constexpr Stage kStages[] = {{2, "on"}, {25, "stage.1"}, {35, "stage.2"}, {38, "stage.3"}, {39.5f, "stage.4"}, {41, "stage.5"}, {43.6f, "stage.6"}};
}

struct SpikeView::Data {
    std::vector<MaterialCpu> mat;
    std::vector<P<ID3D11ShaderResourceView>> tex;
    std::vector<Paint> pin;
    Model planted, mine, theirs, screen, arms;  // arms: only the bones
    BotClip idle, pulse, opens, half, whole, closes, start, loop, stop;
    Model ring, cracks;  // on the ground
    Bone ringAt, cracksAt;
    std::vector<BombSite> sites;
    int core = 0, defusing = 0, defused = 0;  // materials
    std::vector<int> looks[3];  // which material each one wears: normal, defusing and defused
    Bone screenAt;
    int screenMat = 0;
    std::vector<std::vector<float>> screenSteps;  // the numbers of its material, from the start to the end of the defuse
    WeaponEffects fx;
    std::vector<SoundEvent> sounds;
    std::vector<std::vector<float>> curves[kSounds];
};

bool SpikeView::init(Renderer& v, const std::filesystem::path& file, std::string& error) try {
    data_.reset();
    auto o = std::make_shared<Data>();
    FileReader l = openLook(file, kVersion);
    ID3D11Device* d = v.dev();
    std::vector<TextureCpu> ts;
    std::vector<PaintCpu> pt;
    readMaterials(l, ts, o->mat);
    readPaints(l, pt, o->mat.size(), ts.size());
    const auto material = [&] {
        const int m = l.one<int>();
        if (m < 0 || size_t(m) >= o->mat.size()) throw std::runtime_error("bad material of the spike");
        return m;
    };
    o->planted = readModel(l, d, o->mat.size());
    for (BotClip* c : {&o->idle, &o->pulse, &o->opens, &o->half, &o->whole, &o->closes}) *c = readClip(l, o->planted.names.size(), 1);
    o->core = material();
    o->defusing = material();
    o->defused = material();
    for (auto [model, at] : {std::pair{&o->ring, &o->ringAt}, {&o->cracks, &o->cracksAt}}) {
        if (l.one<int>()) *model = readModel(l, d, o->mat.size());
        l.copy(at, sizeof(Bone));
    }
    for (size_t left = l.count(32); left > 0; left--) {
        BombSite& s = o->sites.emplace_back();
        s.map = l.text();
        s.name = l.text();
        l.copy(&s.from, 12);
        l.copy(&s.to, 12);
    }
    o->mine = readModel(l, d, o->mat.size());
    o->theirs = readModel(l, d, o->mat.size());
    if (l.one<int>()) o->screen = readModel(l, d, o->mat.size());
    l.copy(&o->screenAt, sizeof(Bone));
    o->screenMat = material();
    const int steps = l.one<int>(), numbers = l.one<int>();
    if (steps < 0 || steps > 1000 || numbers < 0 || numbers > 4096) throw std::runtime_error("bad screen of the defuser");
    o->screenSteps.assign(size_t(steps), std::vector<float>(size_t(numbers)));
    for (auto& s : o->screenSteps)
        if (numbers) l.copy(s.data(), s.size() * 4);
    const size_t bones = l.count(8);
    if (!bones || bones > kMaxBones) throw std::runtime_error("bad arms");
    for (size_t i = 0; i < bones; i++) {
        o->arms.names.push_back(l.text());
        o->arms.parents.push_back(l.one<int>());
        if (o->arms.parents[i] >= int(i)) throw std::runtime_error("bones out of order");
        l.copy(&o->arms.base.emplace_back(), sizeof(Bone));
    }
    for (BotClip* c : {&o->start, &o->loop, &o->stop}) *c = readClip(l, bones, 1);
    o->fx.read(l, d, o->mat.size(), false);
    if (l.one<int>() != kSounds) throw std::runtime_error("missing sounds of the spike");
    for (int k = 0; k < kSounds; k++) {
        o->sounds.push_back(readEvent(l));
        for (SoundVoice& s : o->sounds.back().voices) {
            s.quieter = l.one<float>();
            s.louder = l.one<float>();
            l.copy(o->curves[k].emplace_back(41).data(), 164);
        }
    }
    for (size_t i = 0; i < o->mat.size() && i < pt.size(); i++)
        if (!o->mat[i].mode && pt[i].exists) o->mat[i].mode = 3;
    for (int k = 0; k < 3; k++) {
        for (size_t i = 0; i < o->mat.size(); i++) o->looks[k].push_back(int(i));
        o->looks[k][size_t(o->core)] = k == 0 ? o->core : k == 1 ? o->defusing : o->defused;
    }
    smoothGradients(ts, pt);
    o->tex = createTextures(d, ts);
    o->pin = Paints::create(d, pt, o->tex);
    pi_.init(d);
    fx_.init(d);
    inHands_.init(d);
    data_ = std::move(o);
    fx_.prepare(data_, data_->fx, data_->pin);
    again();
    return true;
} catch (const std::exception& e) {
    error = e.what();
    return false;
}

BotRenderer::Held SpikeView::defuser() const {
    return data_ ? BotRenderer::Held{&data_->theirs, &data_->mat, &data_->tex, &data_->pin} : BotRenderer::Held{};
}

std::vector<BombSite> SpikeView::sites(const std::string& map) const {
    std::vector<BombSite> r;
    if (data_)
        for (const BombSite& s : data_->sites)
            if (s.map == map) r.push_back(s);
    return r;
}

void SpikeView::again() {
    fx_.clear();
    inHands_.clear();
    state_ = Spike::Planted;
    idle_ = pulse_ = sinceEnd_ = defused_ = 0;
    every_ = 1;
    sinceBeep_ = 9;
    beeps_ = 0;
    stage_ = -1;
    holder_ = Spike::kNobody;
    longBeep_ = red_ = false;
    beep_.clear();
}

void SpikeView::turnOff() {
    if (stage_ >= 0) fx_.turnOff(kStages[stage_].effect);
    if (!beep_.empty()) fx_.turnOff(beep_);
}

void SpikeView::quiet(Sound* sound) {
    if (!std::exchange(sounding_, false) || !sound) return;
    for (int k = Stage1; k <= Charge; k++) sound->stop(data_->sounds[size_t(k)]);
    sound->stop(data_->sounds[LongBeep]);
}

void SpikeView::effect(Particles& where, const std::string& action) { where.bind(data_, data_->fx, data_->pin, action, false, {}); }

float SpikeView::distance(const Ear& ear) const {
    const Vec3 d = pos_ - ear.at;
    return std::sqrt(dot(d, d));
}

void SpikeView::show(const SpikeSpot& at) {
    if (!data_) return;
    if (!shown_ || state_ != Spike::Planted || beeps_) again();
    shown_ = true;
    pos_ = at.pos;
    yaw_ = at.yaw;
}

void SpikeView::kills(Sound* sound, const Ear& ear, const std::vector<Vec3>& bots) {
    if (!data_ || bots.empty()) return;
    for (const Vec3& at : bots) fx_.release(data_, data_->fx, data_->pin, "kills", {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at.x, at.y, at.z, 1});
    if (sound) sound->playDistant(data_->sounds[KillsBot], data_->curves[KillsBot], distance(ear), ear.toward(pos_));
}

void SpikeView::killsPlayer(Sound* sound) {
    if (!data_) return;
    effect(fx_, "killed");
    if (sound) sound->play(data_->sounds[KillsPlayer]);
}

void SpikeView::update(const Spike* s, bool runs, Sound* sound, const Ear& ear) {
    if (!data_) return;
    if (!s) {
        if (std::exchange(shown_, false)) {
            quiet(sound);
            again();
        }
        return;
    }
    // another round
    if (!shown_ || s->left() > left_ + .01f || (state_ != Spike::Planted && s->state() == Spike::Planted)) {
        quiet(sound);
        if (sound)
            for (int k : {int(Explosion), int(Ring)}) sound->stop(data_->sounds[size_t(k)]);
        again();
        stage_ = -1;
        for (int k = 0; k < int(std::size(kStages)); k++)
            if (s->elapsed() > kStages[k].at + 1) stage_ = k;
        // what charges it goes on for as long as it takes; the light of when it turns on does not
        if (stage_ > 0) effect(fx_, kStages[stage_].effect);
    }
    shown_ = true;
    pos_ = s->pos();
    yaw_ = s->yaw();
    left_ = s->left();
    if (runs) defused_ = std::max(s->progress() / Spike::kDefuse, defused_ - ear.dt * kLetsGo);
    red_ = s->holder() != Spike::kNobody;
    every_ = Spike::kEvery[s->pace()];
    const float dist = distance(ear);
    const Direction toward = ear.toward(pos_);
    const auto once = [&](int which) {
        if (sound) sound->playDistant(data_->sounds[size_t(which)], data_->curves[which], dist, toward);
    };
    const bool planted = s->state() == Spike::Planted;
    if (!runs || s->state() == Spike::Defused) quiet(sound);
    else if (sound && planted && s->beeps() > 0 && !std::exchange(sounding_, true)) {
        // they are all of a single sound, which starts when it is planted
        for (int k = Stage1; k <= Charge; k++) sound->playFollowed(data_->sounds[size_t(k)], data_->curves[k], dist, toward, s->elapsed());
        if (longBeep_) sound->playFollowed(data_->sounds[LongBeep], data_->curves[LongBeep], dist, toward, Spike::kLongBeep - left_);
    }
    if (sound && sounding_) {
        for (int k = Stage1; k <= Charge; k++) sound->follow(data_->sounds[size_t(k)], data_->curves[k], dist, toward);
        sound->follow(data_->sounds[LongBeep], data_->curves[LongBeep], dist, toward);
    }
    if (!runs) return;

    if (planted) {
        const int before = stage_;
        while (stage_ + 1 < int(std::size(kStages)) && s->elapsed() >= kStages[stage_ + 1].at) stage_++;
        if (stage_ != before) {
            if (before >= 0) fx_.turnOff(kStages[before].effect);
            effect(fx_, kStages[stage_].effect);
        }
        if (s->beeps() != std::exchange(beeps_, s->beeps())) {
            once(Beep);
            if (!beep_.empty()) fx_.turnOff(beep_);
            effect(fx_, beep_ = (red_ ? "beepred." : "beep.") + std::to_string(s->pace()));
            sinceBeep_ = 0;
        }
        if (left_ <= Spike::kLongBeep && !std::exchange(longBeep_, true) && sound)
            sound->playFollowed(data_->sounds[LongBeep], data_->curves[LongBeep], dist, toward);
    }
    if (const int holder = s->holder(); holder != std::exchange(holder_, holder) && holder != Spike::kNobody && planted) once(DefuseStart);
    if (s->state() == std::exchange(state_, s->state())) return;
    turnOff();
    if (state_ == Spike::Defused) {
        effect(fx_, "defused");
        once(ShutDown);
    } else if (state_ == Spike::Exploded) {
        if (sound) sound->stop(data_->sounds[LongBeep]);
        effect(fx_, "explosion");
        once(Explosion);
        // the ring is heard from the edge of the explosion, which comes to whoever hears it
        if (sound) sound->playFollowed(data_->sounds[Ring], data_->curves[Ring], dist, toward);
    }
    if (sound && state_ == Spike::Exploded) sound->follow(data_->sounds[Ring], data_->curves[Ring], std::max(0.f, dist - s->blast()), toward);
}

void SpikeView::frame(Renderer& v, const Frame& f, const Camera& lens, float fov) {
    ID3D11DeviceContext* x = v.ctx();
    ModelFrame q{};
    cameraMatrix(lens, v.aspect(), q.vp);
    std::memcpy(q.eye, &f.cam.eye, 12);
    std::memcpy(q.sun, &f.sun, 12);
    q.light[0] = f.light.sun * f.sunVisible;
    q.light[1] = f.light.ambient;
    q.light[2] = f.light.exposure;
    pi_.climb(x, pi_.cb.Get(), &q, sizeof q);
    pi_.bind(x);
    pi_.models(x);
    PaintFrame p;
    p.cam = f.cam;
    p.fov = fov;
    p.aspect = v.aspect();
    p.width = v.width();
    p.height = v.height();
    p.air(f.air);
    p.sun = f.sun;
    p.sunColor = Vec3{1, .9f, .75f} * (f.light.sun * (.2f + .8f * f.sunVisible));
    p.reflection = f.reflection;
    pi_.originals.frame(x, p);
}

// The states of its animation: opens when planted, turns to each half of the defuse as it goes and closes at the end.
std::vector<Bone> SpikeView::pose() const {
    const Data& d = *data_;
    // a clip leaves out the bones that stay as in the model: over another one, those have to go back
    const auto over = [&](const BotClip& c, float weight, std::vector<Bone>& pose) {
        std::vector<Bone> whole = d.planted.base;
        play(d.planted, c, idle_, true, 1, whole);
        for (size_t i = 0; i < pose.size(); i++) pose[i] = mix(pose[i], whole[i], weight);
    };
    std::vector<Bone> r = d.planted.base;
    if (state_ == Spike::Defused) {
        play(d.planted, d.closes, sinceEnd_, false, 1, r);
        return r;
    }
    const float opened = Spike::kFuse - left_;
    if (left_ > 0 && opened < d.opens.dur && defused_ <= 0) play(d.planted, d.opens, opened, false, 1, r);
    else if (defused_ < .5f) {
        play(d.planted, d.idle, idle_, true, 1, r);
        if (defused_ > 0) over(d.half, defused_ * 2, r);
    } else {
        play(d.planted, d.half, idle_, true, 1, r);
        over(d.whole, defused_ * 2 - 1, r);
    }
    play(d.planted, d.pulse, pulse_, true, 1, r);
    return r;
}

void SpikeView::drawSolid(Renderer& v, const Frame& f) {
    if (!data_ || !shown_) return;
    ID3D11DeviceContext* x = v.ctx();
    frame(v, f, f.cam, 0);
    pi_.originals.mark = 0;
    idle_ += f.dt;
    pulse_ += f.dt * kFullTurn / every_;
    sinceBeep_ += f.dt;
    sinceEnd_ = state_ == Spike::Planted ? 0 : sinceEnd_ + f.dt;
    const Model& m = data_->planted;
    const float c = std::cos(yaw_), s = std::sin(yaw_);
    ground_ = {c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, pos_.x, pos_.y, pos_.z, 1};
    const Matrix world = Matrix{kScale, 0, 0, 0, 0, kScale, 0, 0, 0, 0, kScale, 0, 0, 0, 0, 1} * ground_;
    bones_ = placed(m, pose());
    for (size_t i = 0; i < bones_.size(); i++) skin_[i] = m.inverse[i] * (bones_[i] = bones_[i] * world);
    drawModel(x, false);
}

void SpikeView::drawModel(ID3D11DeviceContext* x, bool translucent) {
    // nothing is left of it after the explosion
    if (state_ == Spike::Exploded) return;
    const Matrix world = Matrix{kScale, 0, 0, 0, 0, kScale, 0, 0, 0, 0, kScale, 0, 0, 0, 0, 1} * ground_;
    pi_.draw(x, data_->planted, skin_, data_->mat, data_->tex, data_->pin, world, translucent, &data_->looks[state_ == Spike::Defused ? 2 : red_ ? 1 : 0]);
    if (!translucent) return;
    for (const auto& [model, at] : {std::pair{&data_->cracks, &data_->cracksAt}, {&data_->ring, &data_->ringAt}}) {
        if (model->sections.empty()) continue;
        BoneMatrices one{};
        one[0] = matrix(*at) * ground_;
        pi_.draw(x, *model, one, data_->mat, data_->tex, data_->pin, one[0], true);
    }
}

void SpikeView::draw(Renderer& v, const Frame& f) {
    if (!data_ || !shown_ || bones_.empty()) return;
    ID3D11DeviceContext* x = v.ctx();
    frame(v, f, f.cam, 0);
    pi_.originals.mark = 0;
    const Model& m = data_->planted;
    fx_.step(f.dt, 0, [&](const std::string& point, Matrix& at) {
        if (point == "Eyes") {
            at = Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, kEyes, 0, 0, 1} * eyeOf(f.cam);
            return true;
        }
        const int bone = point == "Ground" ? -1 : m.bone(point.c_str());
        at = bone >= 0 ? bones_[size_t(bone)] : ground_;
        return true;
    }, eyeOf(f.cam));
    pi_.originals.scene(v.copyScene());
    ID3D11ShaderResourceView *z = nullptr, *mark = nullptr;
    v.copyDepth(z, mark);
    pi_.originals.depth(z, mark);
    drawModel(x, true);
    fx_.warm(x, pi_.originals);
    fx_.draw(v, pi_.originals, f.cam);
    pi_.originals.depth(nullptr, nullptr);
    pi_.originals.scene(nullptr);
}

void SpikeView::drawHands(Renderer& v, const Frame& f, const Hands& hands, float t, float leaves, float progress) {
    if (!data_) return;
    ID3D11DeviceContext* x = v.ctx();
    v.clearDepth();
    Camera lens = f.cam;
    lens.fovH = kWeaponFov;
    frame(v, f, lens, lens.fovH);
    std::vector<Bone> pose = data_->arms.base;
    if (leaves >= 0) play(data_->arms, data_->stop, leaves, false, 1, pose);
    else if (t < data_->start.dur) play(data_->arms, data_->start, t, false, 1, pose);
    else play(data_->arms, data_->loop, t - data_->start.dur, true, 1, pose);
    const std::vector<Matrix> arms = placed(data_->arms, pose);
    // held as any weapon: see Weapon::draw
    int hand = data_->arms.bone("R_WeaponMaster");
    if (hand < 0) hand = data_->arms.bone("R_WeaponPoint");
    if (hand < 0) return;
    Matrix socket = arms[size_t(hand)];
    for (size_t l = 0; l < 3; l++) {
        const float e = 1 / std::max(1e-3f, std::sqrt(socket[l * 4] * socket[l * 4] + socket[l * 4 + 1] * socket[l * 4 + 1] + socket[l * 4 + 2] * socket[l * 4 + 2]));
        for (size_t k = 0; k < 3; k++) socket[l * 4 + k] *= e;
    }
    const Matrix body = Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -kArmsEye, 1} * (f.leftHanded ? mirrored(eyeOf(f.cam)) : eyeOf(f.cam)),
        device = inSocket() * socket * body;
    BoneMatrices ofHands{}, ofDevice{}, ofScreen{};
    const auto& g = handsPose_.of(hands, data_->arms, arms, body, f.dt);
    for (size_t i = 0; i < g.size(); i++) ofHands[i] = hands.model.inverse[i] * g[i] * body;
    const Model& m = data_->mine;
    const std::vector<Matrix> own = placed(m, m.base);
    for (size_t i = 0; i < own.size(); i++) ofDevice[i] = m.inverse[i] * own[i] * device;
    ofScreen[0] = matrix(data_->screenAt) * device;
    if (const auto& steps = data_->screenSteps; !steps.empty()) {
        Paint& p = data_->pin[size_t(data_->screenMat)];
        const auto& now = steps[std::min(steps.size() - 1, size_t(std::max(0.f, progress / Spike::kDefuse) * float(steps.size() - 1)))];
        const UINT size = UINT(now.size() * 4);
        if (!p.living) {
            const CD3D11_BUFFER_DESC b(size, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
            v.dev()->CreateBuffer(&b, nullptr, &p.living);
        }
        if (D3D11_MAPPED_SUBRESOURCE r; p.living && SUCCEEDED(x->Map(p.living.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &r))) {
            std::memcpy(r.pData, now.data(), size);
            x->Unmap(p.living.Get(), 0);
            p.alive = true;
        }
    }
    if (leaves < 0 && !inHands_.has("defusing")) effect(inHands_, "defusing");
    if (leaves >= 0) inHands_.turnOff("defusing");
    inHands_.step(f.dt, 0, [&](const std::string&, Matrix& at) {
        at = device;
        return true;
    }, eyeOf(f.cam));
    for (const bool translucent : {false, true}) {
        if (translucent) {
            pi_.originals.scene(v.copyScene());
            ID3D11ShaderResourceView *z = nullptr, *mark = nullptr;
            v.copyDepth(z, mark);
            pi_.originals.depth(z, mark);
        }
        pi_.originals.mark = Paints::kHands;
        pi_.draw(x, hands.model, ofHands, hands.mat, hands.tex, hands.pin, body, translucent);
        pi_.originals.mark = Paints::kWeapon;
        pi_.draw(x, m, ofDevice, data_->mat, data_->tex, data_->pin, device, translucent);
        if (!data_->screen.sections.empty()) pi_.draw(x, data_->screen, ofScreen, data_->mat, data_->tex, data_->pin, ofScreen[0], translucent);
    }
    inHands_.draw(v, pi_.originals, f.cam);
    pi_.originals.depth(nullptr, nullptr);
    pi_.originals.scene(nullptr);
}
