// The weapon with its skin out of the hands of the player, for the body it falls with.
#include "game/weapons/weapon_internal.h"
#include "game/weapons/same_axes.h"

HeldGun Weapon::asSeen(const std::string& name, const std::string& color, unsigned side) const {
    HeldGun r;
    // the one in use; with the knife in the hand, one of those kept
    const Item* of = item_ && item_->name == name ? item_.get() : nullptr;
    if (of) side = side_;
    else
        for (const auto& kept : stored_)
            if (kept->name == name && colorOf(kept->skin) == color) of = kept.get();
    if (!of || !of->skinPack || of->base->num.knife.exists) return r;
    const Package &base = *of->base, &skin = *of->skinPack;
    const Model& m = skin.mod[1];
    const auto idle = [](const Package& p, int im) {
        const auto i = p.anims.find({names::kIdle, im});
        return i == p.anims.end() ? nullptr : &i->second;
    };
    const auto stand = [](const Anim* a, const Model& of1) {
        return a && !a->additive && !a->q.empty() && a->q[0].size() == of1.base.size() ? a->q[0] : of1.base;
    };

    // the same as pose(), standing still
    std::vector<Bone> now = stand(idle(skin, 1), m);
    const auto common = globals(m, now);  // the magazines follow this one: see draw()
    if (skin.attachment.empty()) add(m, now, idle(skin, 1), 0, false, 1);
    else {
        const auto attached = stand(idle(skin, 2), m);
        for (size_t i = 0; i < now.size(); i++)
            if (const float w = skin.attachment[i]; w > 0) now[i] = w >= 1 ? attached[i] : mix(now[i], attached[i], w);
        add(m, now, idle(skin, 2), 0, false, 1);
    }
    const auto g = globals(m, now);

    const auto put = [&](const Model& model, const Package& owner, const std::vector<Matrix>& places, const Matrix& root) {
        HeldGun::Part p{&model, &owner.mat, &owner.tex, &owner.pin, &owner.fx.wears, {}, root};
        for (size_t i = 0; i < places.size(); i++) p.bones.push_back(model.inverse[i] * places[i] * root);
        r.parts.push_back(std::move(p));
    };
    // a piece with a place of its own, and no bones that move
    const auto attach = [&](const Model& model, const Package& owner, const Matrix& root) {
        r.parts.push_back({&model, &owner.mat, &owner.tex, &owner.pin, &owner.fx.wears, {root}, root});
    };
    const auto find = [&](const std::string& n, Matrix& at) {
        if (const int o = m.bone(n.c_str()); o >= 0) {
            at = g[size_t(o)];
            return true;
        }
        for (const Package* p : {&skin, &base})
            for (const FxPoint& k : p->fx.points)
                if (_stricmp(k.name.c_str(), n.c_str()) == 0)
                    if (const int o = m.bone(k.bone.c_str()); o >= 0) {
                        at = matrix(k.local) * g[size_t(o)];
                        return true;
                    }
        return false;
    };
    const Matrix still{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    put(m, skin, g, still);
    if (const int o = m.bone("Magazine_Main"); o >= 0 && skin.hasMagazine) attach(skin.mod[2], skin, common[size_t(o)]);
    const Ammo& ammo = skin.mun;
    // the hands keep the spare one out of their sight until the reload: only one that is on the weapon falls with it
    if (const int o = m.bone("Magazine_Extra"), main = m.bone("Magazine_Main"); o >= 0 && ammo.hasSecond && ammo.second == 1
        && main >= 0 && isTogether(placeOn(common[size_t(main)]), placeOn(common[size_t(o)]))) attach(ammo.seg, skin, common[size_t(o)]);
    if (ammo.hasBullet && ammo.shows) {
        const int left = ammo.hidesOnShot && of == item_.get() ? std::min(ammo.count, bullets) : ammo.count;
        for (int k = 0; k < left; k++)
            if (Matrix at; find(k ? ammo.point + std::to_string(k + 1) : ammo.point, at)) attach(ammo.bullet, skin, at);
    }
    if (skin.hasJoined) {
        const Model& j = skin.joined;
        std::vector<Matrix> places(j.names.size());
        for (size_t i = 0; i < places.size(); i++) {
            const int o = m.bone(j.names[i].c_str());
            places[i] = o >= 0 ? g[size_t(o)] : j.parents[i] < 0 ? matrix(j.base[i]) : matrix(j.base[i]) * places[size_t(j.parents[i])];
        }
        put(j, skin, places, still);
    }
    for (const Extra& e : skin.extras) {
        // what only shows during an action stays out
        if (e.point.starts_with(names::kPiece) || !e.action.empty() || (e.options && int(side % unsigned(e.options)) != e.option)) continue;
        Matrix at = still;
        find(e.point, at);
        attach(e.m, skin, matrix(e.local) * at);
    }
    const Package& owner = skin.pieces.empty() ? base : skin;
    for (const Piece& p : owner.pieces) {
        const int o = m.bone(p.bone.c_str());
        if (o < 0) continue;
        // the sight closed, as out of the aim
        const auto &open = p.clip[0].q, &close = p.clip[1].q, &stopped = p.clip[2].q;
        const auto places = globals(p.m, p.type ? p.m.base : !close.empty() ? close.back() : !open.empty() ? open.front()
            : !stopped.empty() ? stopped.front() : p.m.base);
        const Matrix on = Matrix{p.scale, 0, 0, 0, 0, p.scale, 0, 0, 0, 0, p.scale, 0, 0, 0, 0, 1} * g[size_t(o)];
        put(p.m, owner, places, on);
        const std::string mine = p.type ? names::kPiece1Prefix : names::kPiece0Prefix;
        for (const Extra& e : owner.extras)
            if (e.point.starts_with(mine)) {
                const int b = p.m.bone(e.point.c_str() + mine.size());
                attach(e.m, owner, matrix(e.local) * (b >= 0 ? places[size_t(b)] * on : on));
            }
    }

    // a skin may have other bones, or move them: the common weapon says how all of them are held
    const Model& plain = base.mod[1];
    const auto at = globals(plain, stand(idle(base, 1), plain));
    for (size_t i = 0; i < at.size(); i++) r.marks.push_back({plain.names[i], {at[i][12], at[i][13], at[i][14]}});
    r.base = of->base;
    r.skin = of->skinPack;
    // whatever was being done ends by itself, as with the weapon at rest in the hand
    r.glow = [p = of->skinPack, interval = 1 / std::max(.5f, base.num.shot.fireRate)](ID3D11DeviceContext* x) {
        p->fx.applyGlows(x, p->pin, "", 99, names::kShoot, 99, match.total, interval);
        p->fx.dress(p->mat.size(), "", 99, names::kShoot, 99);
    };
    return r;
}
