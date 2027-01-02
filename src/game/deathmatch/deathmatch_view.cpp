#include "game/deathmatch/deathmatch_view.h"
#include "game/weapons/weapon_internal.h"
#include "game/weapons/clip_pose.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

struct DeathmatchView::Data {
    std::vector<MaterialCpu> mat;
    std::vector<P<ID3D11ShaderResourceView>> tex;
    std::vector<Paint> pin;
    std::map<std::string, std::vector<FreeStart>> starts;  // by the name the map has in the files
    int protection = 0;  // material
    float comes = 0;  // seconds it takes to come in
    std::vector<std::vector<float>> numbers;  // of that material, along them
    WeaponEffects fx;
    std::vector<SoundEvent> sounds;
    std::vector<std::vector<float>> curves[kSounds];
};

bool DeathmatchView::init(Renderer& v, const std::filesystem::path& file, std::string& error) try {
    shield_ = {};
    data_.reset();
    auto o = std::make_shared<Data>();
    FileReader l = openLook(file, kVersion);
    ID3D11Device* d = v.dev();
    std::vector<TextureCpu> ts;
    std::vector<PaintCpu> pt;
    readMaterials(l, ts, o->mat);
    readPaints(l, pt, o->mat.size(), ts.size());
    for (size_t maps = l.count(8); maps > 0; maps--) {
        std::vector<FreeStart>& all = o->starts[l.text()];
        for (size_t left = l.count(20); left > 0; left--) {
            FreeStart& s = all.emplace_back();
            l.copy(&s.feet, 12);
            s.initial = l.one<int>() != 0;
            s.yaws.resize(l.count(4));
            for (float& y : s.yaws) y = l.one<float>();
        }
    }
    o->protection = l.one<int>();
    o->comes = l.one<float>();
    o->numbers.resize(l.count(4));
    const size_t each = l.count(4);
    for (std::vector<float>& n : o->numbers) l.copy((n = std::vector<float>(each)).data(), each * 4);
    if (size_t(o->protection) >= o->mat.size() || o->comes <= 0 || o->numbers.empty()) throw std::runtime_error("bad protection of who comes back");
    o->fx.read(l, d, o->mat.size(), false);
    if (l.one<int>() != kSounds) throw std::runtime_error("missing sounds of the deathmatch");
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
    // the light that goes up over the pack came out as white stripes: without it
    for (size_t i = 0; i < o->mat.size() && i < pt.size(); i++)
        if (o->mat[i].name.ends_with("m_healthPack_01"))
            for (const PaintCpu::Texture& t : pt[i].textures)
                if (t.id >= 0 && size_t(t.id) < ts.size()) ts[size_t(t.id)] = {61, 0, 1, 1, {{0}}};
    smoothGradients(ts, pt);
    o->tex = createTextures(d, ts);
    o->pin = Paints::create(d, pt, o->tex);
    pi_.init(d);
    fx_.init(d);
    shield_ = {&o->mat, &o->tex, &o->pin, o->protection, o->comes, &o->numbers, {}};
    data_ = std::move(o);
    fx_.prepare(data_, data_->fx, data_->pin);
    return true;
} catch (const std::exception& e) {
    error = e.what();
    return false;
}

std::vector<FreeStart> DeathmatchView::starts(const std::string& map) const {
    if (!data_) return {};
    const auto i = data_->starts.find(map);
    return i == data_->starts.end() ? std::vector<FreeStart>{} : i->second;
}

void DeathmatchView::clear(Sound* sound) {
    if (!data_) return;
    if (sound)
    {
        for (const auto& [id, at] : seen_) sound->stop(data_->sounds[Loop], id);
        sound->stop(data_->sounds[Protected]);
    }
    shield_.since.clear();
    seen_.clear();
    fx_.clear();
}

const BotShield* DeathmatchView::shield() const { return data_ ? &shield_ : nullptr; }

void DeathmatchView::update(const Deathmatch& game, const std::vector<Bot>& bots, bool took, Sound* sound, const SpikeView::Ear& ear) {
    if (!data_) return;
    const auto away = [&](const Vec3& at) { const Vec3 d = at - ear.at; return std::sqrt(dot(d, d)); };
    // who comes back, until it moves or shoots
    shield_.since.resize(bots.size(), BotShield::kNone);
    for (size_t i = 0; i < bots.size(); i++) {
        const Bot& b = bots[i];
        float& since = shield_.since[i];
        const bool had = since >= 0, has = b.alive && b.safe > 0;
        since = !has ? BotShield::kNone : had ? since + ear.dt : 0;
        if (!sound || (!has && !had)) continue;
        const Vec3 at = b.j.pos + Vec3{0, 0, 100};
        const auto once = [&](Sounds which) { sound->playDistant(data_->sounds[which], data_->curves[which], away(at), ear.toward(at)); };
        if (has && !had) {
            once(Back);
            sound->playFollowed(data_->sounds[Protected], data_->curves[Protected], away(at), ear.toward(at), 0, int(i));
        } else if (has) sound->follow(data_->sounds[Protected], data_->curves[Protected], away(at), ear.toward(at), int(i));
        else {
            sound->stop(data_->sounds[Protected], int(i));
            once(Exposed);
        }
    }
    for (const Deathmatch::Pack& p : game.packs()) {
        if (!seen_.emplace(p.id, p.at).second) continue;
        fx_.release(data_, data_->fx, data_->pin, "pack", {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, p.at.x, p.at.y, p.at.z, 1}, p.id, true);
        if (!sound) continue;
        sound->playDistant(data_->sounds[Creation], data_->curves[Creation], away(p.at), ear.toward(p.at));
        sound->playFollowed(data_->sounds[Loop], data_->curves[Loop], away(p.at), ear.toward(p.at), 0, p.id);
    }
    std::erase_if(seen_, [&](const auto& s) {
        const auto& [id, at] = s;
        const bool stays = std::any_of(game.packs().begin(), game.packs().end(), [&](const Deathmatch::Pack& p) { return p.id == id; });
        if (stays) {
            if (sound) sound->follow(data_->sounds[Loop], data_->curves[Loop], away(at), ear.toward(at), id);
            return false;
        }
        fx_.turnOff(id);
        if (sound) sound->stop(data_->sounds[Loop], id);
        return true;
    });
    if (took && sound) sound->play(data_->sounds[Pickup]);
}

void DeathmatchView::draw(Renderer& v, const SpikeView::Frame& f) {
    if (!data_) return;
    fx_.step(f.dt, 0, [&](const std::string&, Matrix& at) {
        at = eyeOf(f.cam);
        return true;
    }, eyeOf(f.cam));
    ID3D11DeviceContext* x = v.ctx();
    fx_.warm(x, pi_.originals);
    if (!fx_.count()) return;
    ModelFrame q{};
    cameraMatrix(f.cam, v.aspect(), q.vp);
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
    p.aspect = v.aspect();
    p.width = v.width();
    p.height = v.height();
    p.air(f.air);
    p.sun = f.sun;
    p.sunColor = Vec3{1, .9f, .75f} * (f.light.sun * (.2f + .8f * f.sunVisible));
    p.reflection = f.reflection;
    pi_.originals.frame(x, p);
    pi_.originals.scene(v.copyScene());
    ID3D11ShaderResourceView *z = nullptr, *mark = nullptr;
    v.copyDepth(z, mark);
    pi_.originals.depth(z, mark);
    fx_.draw(v, pi_.originals, f.cam);
    pi_.originals.depth(nullptr, nullptr);
    pi_.originals.scene(nullptr);
}
