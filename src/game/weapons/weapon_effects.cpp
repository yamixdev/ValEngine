// Effects of a weapon or skin: reading, and the glows and colors its actions put on the materials.
#include "game/weapons/effects_internal.h"

namespace {
    // Unreal modules the engine knows; the others are ignored.
    const std::map<std::string, FxModule::Type> kTypes = { {"Lifetime", FxModule::Life}, {"PreciseLifetime", FxModule::Life},
        {"Size", FxModule::Size}, {"SizeMultiplyLife", FxModule::SizeOverLife}, {"SizeScale", FxModule::SizeScale},
        {"SizeScaleBySpeed", FxModule::SizeBySpeed}, {"Color", FxModule::Color}, {"ColorOverLife", FxModule::ColorOverLife},
        {"ColorScaleOverLife", FxModule::ColorScale}, {"VariantColor", FxModule::SkinColor}, {"Location", FxModule::Place},
        {"LocationPrimitiveSphere", FxModule::Sphere}, {"LocationPrimitiveCylinder", FxModule::Cylinder},
        {"LocationBoneSocket", FxModule::FxBone}, {"Velocity", FxModule::Speed},
        {"VelocityOverLifetime", FxModule::VelocityOverLife}, {"VelocityCone", FxModule::Cone},
        {"Acceleration", FxModule::Acceleration}, {"AccelerationConstant", FxModule::ConstantAcceleration},
        {"AccelerationDrag", FxModule::Drag}, {"Rotation", FxModule::Spin}, {"RotationRate", FxModule::SpinRate},
        {"RotationRateMultiplyLife", FxModule::SpinRateOverLife}, {"MeshRotation", FxModule::ModelSpin},
        {"MeshRotationRate", FxModule::ModelSpinRate}, {"MeshRotationRateMultiplyLife", FxModule::ModelSpinRateOverLife},
        {"SubUV", FxModule::SubImage}, {"ParameterDynamic", FxModule::Parameters}, {"CameraOffset", FxModule::Offset},
        {"PivotOffset", FxModule::Pivot}, {"OrientationAxisLock", FxModule::Axis}, {"Orbit", FxModule::Orbit},
        {"LocationEmitter", FxModule::OfEmitter}, {"VelocityInheritParent", FxModule::InheritVelocity},
        {"SubUVMovie", FxModule::SubFilm}, {"LocationDirect", FxModule::DirectPlace},
        {"AccelerationOverLifetime", FxModule::AccelerationOverLife}, {"AttractorPoint", FxModule::Attractor},
        {"RotationOverLifetime", FxModule::SpinOverLife}, {"MeshRotationRateOverLife", FxModule::ModelSpinRateSum},
        {"SourceMovement", FxModule::FollowsSource}, {"LocationWorldOffset", FxModule::WorldPlace}};
}

bool WeaponEffects::swap(const std::string& a) const { return std::find(replaced.begin(), replaced.end(), a) != replaced.end(); }

void WeaponEffects::read(FileReader& l, ID3D11Device* d, size_t materials, bool skin) {
    auto bone = [&] {
        Bone o;
        l.copy(&o, 40);
        return o;
    };
    auto failure = [](bool f) { if (f) throw std::runtime_error("bad weapon effect"); };
    points.resize(l.count(48));
    for (auto& p : points) {
        p.name = l.text();
        p.bone = l.text();
        p.local = bone();
    }
    models.resize(l.count(12));
    for (auto& m : models) {
        const int nv = l.one<int>(), ni = l.one<int>(), ns = l.one<int>();
        failure(nv < 0 || ni < 0 || ns < 0 || size_t(nv) * 76 + size_t(ni) * 4 + size_t(ns) * 12 > l.b.size() - l.p);
        std::vector<char> v(size_t(nv) * 76);
        if (nv) l.copy(v.data(), v.size());
        Vec3 smallest{1e9f, 1e9f, 1e9f}, largest{-1e9f, -1e9f, -1e9f};
        for (size_t k = 0; k < v.size(); k += 76) {
            Vec3 q;
            std::memcpy(&q, &v[k], 12);
            smallest = {std::min(smallest.x, q.x), std::min(smallest.y, q.y), std::min(smallest.z, q.z)};
            largest = {std::max(largest.x, q.x), std::max(largest.y, q.y), std::max(largest.z, q.z)};
        }
        if (nv) {
            m.middle = (smallest + largest) * .5f;
            m.half = (largest - smallest) * .5f;
        }
        std::vector<unsigned> ix(static_cast<size_t>(ni));
        if (ni) l.copy(ix.data(), ix.size() * 4);
        for (unsigned i : ix) failure(i >= unsigned(nv));
        m.parts.resize(size_t(ns));
        for (auto& p : m.parts) {
            l.copy(&p, 12);
            failure(p.mat < 0 || p.start < 0 || p.total < 0 || p.start + p.total > ni);
        }
        if (nv && ni) {
            const CD3D11_BUFFER_DESC a(UINT(v.size()), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE),
                b(UINT(ix.size() * 4), D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_IMMUTABLE);
            const D3D11_SUBRESOURCE_DATA sa{v.data(), 0, 0}, sb{ix.data(), 0, 0};
            failure(FAILED(d->CreateBuffer(&a, &sa, &m.vb)) || FAILED(d->CreateBuffer(&b, &sb, &m.ib)));
        }
    }
    systems.resize(l.count(8));
    for (auto& s : systems) {
        s.name = l.text();
        s.emitters.resize(l.count(12));
        for (auto& e : s.emitters) {
            e.model = l.one<int>();
            failure(e.model < -1 || e.model >= int(models.size()));
            e.parts.resize(l.count(4));
            for (int& p : e.parts) {
                p = l.one<int>();
                failure(p < 0 || size_t(p) >= materials);
            }
            failure(e.model < 0 ? e.parts.size() != 1 : e.parts.size() < models[size_t(e.model)].parts.size());
            for (size_t n = l.count(8); n--;) {
                std::string type = l.text();
                Props p;
                for (size_t k = l.count(8); k--;) {
                    const std::string name = l.text();
                    auto& q = p[name];
                    if (l.one<int>() == 2) q.second = l.text();
                    else {
                        q.first.resize(l.count(4));
                        if (!q.first.empty()) l.copy(q.first.data(), q.first.size() * 4);
                    }
                }
                auto num = [&](const std::string& k, float f) {
                    const auto i = p.find(k);
                    return i == p.end() || i->second.first.empty() ? f : i->second.first[0];
                };
                auto txt = [&](const std::string& k) {
                    const auto i = p.find(k);
                    return i == p.end() ? std::string() : i->second.second;
                };
                auto vet = [&](const std::string& k) {
                    const auto i = p.find(k);
                    return i == p.end() || i->second.first.size() < 3 ? Vec3{} : Vec3{i->second.first[0], i->second.first[1],
                        i->second.first[2]};
                };
                auto cur = [&](const std::string& k) {
                    FxCurve c;
                    const auto i = p.find(k);
                    if (i == p.end() || i->second.first.size() < 8) return c;
                    const auto& f = i->second.first;
                    c.op = int(f[0]);
                    c.n = int(f[1]);
                    c.step = int(f[2]);
                    c.sub = int(f[3]);
                    c.scale = f[4];
                    c.base = f[5];
                    c.gate = int(f[6]);
                    c.v.assign(f.begin() + 7, f.end());
                    if (c.n <= 0 || c.step <= 0 || c.sub < 0 || size_t(c.n) * size_t(c.step) > c.v.size()
                        || (c.op > 1 && c.sub * 2 > c.step))
                        return FxCurve{};
                    return c;
                };
                auto ends = [](const std::string& a, const char* b) { return a.ends_with(b); };
                if (type == "ParticleModuleRequired") {
                    const std::string al = txt("ScreenAlignment"), im = txt("InterpolationMethod"), vi = txt("UVFlippingMode");
                    e.alignment = ends(al, "Rectangle") ? 1 : ends(al, "Velocity") ? 2 : ends(al, "FacingCameraPosition")
                        || ends(al, "DistanceBlend") ? 3 : ends(al, "AwayFromCenter") ? 4 : ends(al, "TypeSpecific") ? 5 : 0;
                    e.name = txt(names::kEmitterName);
                    e.invisible = num(names::kDoesNotDraw, 0) > 0;
                    e.delayFirstOnly = num("bDelayFirstLoopOnly", 0) > 0;
                    if (num("bEmitterDelayUseRange", 0) > 0) e.minDelay = num("EmitterDelayLow", 0);
                    if (num("bEmitterDurationUseRange", 0) > 0) e.minDuration = num("EmitterDurationLow", 0);
                    {
                        const std::string only = txt("SortMode");
                        e.order = ends(only, "NewestFirst") ? 1 : ends(only, "DistanceToView") || ends(only, "ViewProjDepth") ? 2
                            : 0;
                    }
                    e.interpolate = ends(im, "Linear") ? 1 : ends(im, "Linear_Blend") ? 2 : ends(im, "Random")
                        || ends(im, "Random_Blend") ? 3 : 0;
                    e.turns = vi == "FlipUV" ? 1 : vi == "FlipUOnly" ? 2 : vi == "FlipVOnly" ? 3 : vi == "RandomFlipUV" ? 4
                        : vi == "RandomFlipUOnly" ? 5 : vi == "RandomFlipVOnly" ? 6 : vi == "RandomFlipUVIndependent" ? 7 : 0;
                    e.columns = std::max(1, int(num("SubImages_Horizontal", 1)));
                    e.lines = std::max(1, int(num("SubImages_Vertical", 1)));
                    e.duration = num("EmitterDuration", 1);
                    e.laps = int(num("EmitterLoops", 0));
                    e.lag = num("EmitterDelay", 0);
                    e.local = num("bUseLocalSpace", 0) > 0;
                    e.killEnd = num("bKillOnCompleted", 0) > 0;
                    e.killTurnsOff = num("bKillOnDeactivate", 0) > 0;
                    e.origin = vet("EmitterOrigin");
                    {
                        const Vec3 g = vet("EmitterRotation");
                        e.spin = {g.z, g.x, g.y};
                    }
                    continue;  /* the file stores pitch, yaw, roll */
                }
                if (type == "ParticleModuleSpawn") {
                    e.rate = cur("Rate");
                    e.rateScale = cur("RateScale");
                    e.burstScale = cur("BurstScale");
                    for (int k = 0; k < int(num("BurstList.n", 0)) && k < 64; k++) {
                        const std::string b = "BurstList[" + std::to_string(k) + "].";
                        e.bursts.push_back({int(num(b + "Count", 0)), int(num(b + "CountLow", -1)), num(b + "Time", 0)});
                    }
                    continue;
                }
                auto when = [&](const std::string& k) {
                    const std::string v = txt(k);
                    return ends(v, "Spawn") ? FxEmitter::Spawns : ends(v, "Death") ? FxEmitter::Dies : ends(v, "Collision")
                        ? FxEmitter::Bumps : ends(v, "Burst") ? FxEmitter::Burst1 : FxEmitter::Any;
                }
                ;
                /* without a name, one side saves None and the other saves nothing: it is the same event */
                auto noName = [](std::string a) { return a == "None" ? std::string() : a; };
                if (type == "ParticleModuleEventGenerator") {
                    for (int k = 0; k < int(num("Events.n", 0)) && k < 16; k++) {
                        const std::string b = "Events[" + std::to_string(k) + "].";
                        e.notifies.push_back({when(b + "Type"), int(num(b + "Frequency", 0)), num(b + "FirstTimeOnly", 0) > 0,
                            num(b + "LastTimeOnly", 0) > 0, noName(txt(b + "CustomName"))});
                    }
                    continue;
                }
                if (type == "ParticleModuleEventReceiverSpawn" || type == "ParticleModuleEventReceiverKillParticles") {
                    FxEmitter::Listens r;
                    r.when = when("EventGeneratorType");
                    r.name = noName(txt("EventName"));
                    r.inSystem = num("bUsePSysLocation", 0) > 0;
                    r.slays = type.ends_with("KillParticles");
                    r.to = num("bStopSpawning", 0) > 0;
                    r.count = cur("SpawnCount");
                    e.listens.push_back(std::move(r));
                    continue;
                }
                if (type == "ParticleModuleTypeDataRibbon") {
                    e.ribbon = true;
                    e.ribbonStep = num("TilingDistance", 0);
                    const std::string q = txt("RenderAxis");
                    e.ribbonAxis = ends(q, "SourceUp") ? 1 : ends(q, "WorldUp") ? 2 : 0;
                    continue;
                }
                if (type == "ParticleModuleTypeDataBeam2") {
                    e.ribbon = e.beam = true;
                    e.ribbonStep = num("TextureTileDistance", 0);
                    continue;
                }
                if (type == "ParticleModuleTypeDataMesh") {
                    e.rpy = {num("Roll", 0), num("Pitch", 0), num("Yaw", 0)};
                    e.rpyRange = cur("RollPitchYawRange");
                    e.ballEdge = num(names::kBallEdge, 0);
                    e.lyingPanel = s.name.find("ADS_Circle_ProjectionPannel") != std::string::npos;
                    static const char* modes[] = {"XAxisFacing_NoUp", "XAxisFacing_ZUp", "XAxisFacing_NegativeZUp",
                        "XAxisFacing_YUp", "XAxisFacing_NegativeYUp", "LockedAxis_ZAxisFacing", "LockedAxis_NegativeZAxisFacing",
                        "LockedAxis_YAxisFacing", "LockedAxis_NegativeYAxisFacing", "VelocityAligned_ZAxisFacing",
                        "VelocityAligned_NegativeZAxisFacing", "VelocityAligned_YAxisFacing",
                        "VelocityAligned_NegativeYAxisFacing"};
                    if (num("bCameraFacing", 0) > 0) {
                        e.faces = 0;
                        const std::string q = txt("CameraFacingOption");
                        for (int k = 0; k < 13; k++)
                            if (q == modes[k]) e.faces = k;
                    } else if (e.alignment == 5) {
                        const std::string q = txt("MeshAlignment");
                        e.faces = ends(q, "WithSpin") ? 21 : ends(q, "WithLockedAxis") ? 22 : 20;
                    }
                    {
                        const std::string q = txt("AxisLockOption");
                        int k = 0;
                        for (const char* axisName : {"EPAL_X", "EPAL_Y", "EPAL_Z", "EPAL_NEGATIVE_X", "EPAL_NEGATIVE_Y",
                            "EPAL_NEGATIVE_Z"})
                            if (k++; q == axisName) e.axisLock = k;
                    }
                    e.facesDirection = num("bFaceCameraDirectionRatherThanPosition", 0) > 0;
                    e.spinsOnAxis = num("bApplyParticleRotationAsSpin", 0) > 0;
                    continue;
                }
                if (type == "ParticleModuleMeshPivotOffset") {
                    e.modelPivot = vet("PivotOffset");
                    continue;
                }
                if (type == "ParticleModuleSpawnPerUnit") {
                    e.distanceRate = cur("SpawnPerUnit");
                    e.perDistance = std::max(1e-3f, num("UnitScalar", 50));
                    e.noRate = num("bProcessSpawnRate", 1) <= 0;
                    continue;
                }
                if (const size_t i = type.find("ParticleModule"); i != type.npos) type = type.substr(i + 14);
                if (ends(type, "_Seeded")) type.resize(type.size() - 7);
                const auto t = kTypes.find(type);
                if (t == kTypes.end()) continue;
                FxModule m;
                m.type = t->second;
                switch (m.type) {
                    case FxModule::Life:
                        m.c = {cur("Lifetime")};
                        break;
                    case FxModule::Size:
                        m.c = {cur("StartSize")};
                        break;
                    case FxModule::SizeOverLife:
                        m.c = {cur("LifeMultiplier")};
                        m.f = {num("MultiplyX", 1), num("MultiplyY", 1), num("MultiplyZ", 1)};
                        break;
                    case FxModule::SizeScale:
                        m.c = {cur("SizeScale")};
                        break;
                    case FxModule::SizeBySpeed:
                        {
                            auto two = [&](const char* k, float f) {
                                const auto i = p.find(k);
                                if (i == p.end() || i->second.first.size() < 2) {
                                    m.f.push_back(f);
                                    m.f.push_back(f);
                                } else {
                                    m.f.push_back(i->second.first[0]);
                                    m.f.push_back(i->second.first[1]);
                                }
                            };
                            two("SpeedScale", 0);
                            two("MaxScale", 0);
                            break;
                        }
                    case FxModule::Color:
                        m.c = {cur("StartColor"), cur("StartAlpha")};
                        break;
                    case FxModule::ColorOverLife:
                        m.c = {cur("ColorOverLife"), cur("AlphaOverLife")};
                        break;
                    case FxModule::ColorScale:
                        m.c = {cur("ColorScaleOverLife"), cur("AlphaScaleOverLife")};
                        m.f = {num("bEmitterTime", 0)};
                        break;
                    case FxModule::SkinColor:
                        // alpha 0 = color nobody filled in the game: the emitter's stays
                        {
                            const auto i = p.find("BaseColor");
                            if (i == p.end() || i->second.first.size() < 3) continue;
                            m.f = i->second.first;
                            if (m.f.size() > 3 && m.f[3] == 0) continue;
                            break;
                        }
                    case FxModule::Place:
                        m.c = {cur("StartLocation")};
                        break;
                    case FxModule::Sphere:
                    case FxModule::Cylinder:
                        m.c = {cur("StartRadius"), cur("StartLocation"), cur("VelocityScale"), cur("StartHeight")};
                        for (const char* k : {"Positive_X", "Negative_X", "Positive_Y", "Negative_Y", "Positive_Z", "Negative_Z"})
                            m.f.push_back(num(k, 1));
                        m.f.push_back(num("SurfaceOnly", 0));
                        m.f.push_back(num("Velocity", 0));
                        m.f.push_back(num("RadialVelocity", 1));
                        m.f.push_back(ends(txt("HeightAxis"), "_X") ? 0.f : ends(txt("HeightAxis"), "_Y") ? 1.f : 2.f);
                        break;
                    case FxModule::FxBone:
                        for (int k = 0; k < int(num("SourceLocations.n", 0)) && k < 128; k++) {
                            const std::string b = "SourceLocations[" + std::to_string(k) + "].";
                            m.t.push_back(txt(b + "BoneSocketName"));
                            const Vec3 o = vet(b + "Offset") + vet("UniversalOffset");
                            m.f.insert(m.f.end(), {o.x, o.y, o.z});
                        }
                        m.f.push_back(ends(txt("SelectionMethod"), "Random") ? 1.f : 0.f);
                        m.f.push_back(num("bUpdatePositionEachFrame", 0));
                        break;
                    case FxModule::Speed:
                        m.c = {cur("StartVelocity"), cur("StartVelocityRadial")};
                        m.f = {num("bInWorldSpace", 0)};
                        break;
                    case FxModule::VelocityOverLife:
                        m.c = {cur("VelOverLife")};
                        m.f = {num("Absolute", 0), num("bInWorldSpace", 0)};
                        break;
                    case FxModule::OfEmitter:
                        m.t = {txt("EmitterName")};
                        m.f = {ends(txt("SelectionMethod"), "Sequential") ? 1.f : 0.f, num("InheritSourceVelocity", 0) > 0
                            ? num("InheritSourceVelocityScale", 1) : 0.f, num("bInheritSourceRotation", 0) > 0
                            ? num("InheritSourceRotationScale", 1) : 0.f};
                        break;
                    case FxModule::InheritVelocity:
                        m.c = {cur("Scale")};
                        break;
                    case FxModule::SubFilm:
                        m.c = {cur("FrameRate")};
                        m.f = {num("StartingFrame", 1)};
                        break;
                    case FxModule::DirectPlace:
                        m.c = {cur("Location"), cur("LocationOffset")};
                        break;
                    case FxModule::WorldPlace:
                        m.c = {cur("StartLocation")};
                        break;
                    case FxModule::FollowsSource:
                        m.c = {cur("SourceMovementScale")};
                        break;
                    case FxModule::AccelerationOverLife:
                        m.c = {cur("AccelOverLife")};
                        m.f = {num("bAlwaysInWorldSpace", 0)};
                        break;
                    case FxModule::Attractor:
                        m.c = {cur("Position"), cur("Range"), cur("Strength")};
                        m.f = {num("StrengthByDistance", 0), num("bAffectBaseVelocity", 0), num("bUseWorldSpacePosition", 0)};
                        break;
                    case FxModule::SpinOverLife:
                        m.c = {cur("RotationOverLife")};
                        m.f = {num("Scale", 1)};
                        break;
                    case FxModule::ModelSpinRateSum:
                        m.c = {cur("RotRate")};
                        m.f = {num("bScaleRotRate", 0)};
                        break;
                    case FxModule::Cone:
                        {
                            m.c = {cur("Angle"), cur("Velocity")};
                            const Vec3 v = p.count("Direction") ? vet("Direction") : Vec3{ 0, 0, 1 };
                            m.f = {v.x, v.y, v.z};
                            break;
                        }
                    case FxModule::Acceleration:
                        m.c = {cur("Acceleration")};
                        m.f = {num("bAlwaysInWorldSpace", 0)};
                        break;
                    case FxModule::ConstantAcceleration:
                        {
                            const Vec3 a = vet("Acceleration");
                            m.f = {a.x, a.y, a.z, num("bAlwaysInWorldSpace", 0)};
                            break;
                        }
                    case FxModule::Drag:
                        m.c = {cur("DragCoefficientRaw")};
                        break;
                    case FxModule::Spin:
                        m.c = {cur("StartRotation")};
                        break;
                    case FxModule::SpinRate:
                        m.c = {cur("StartRotationRate")};
                        break;
                    case FxModule::SpinRateOverLife:
                        m.c = {cur("LifeMultiplier")};
                        break;
                    case FxModule::ModelSpin:
                        m.c = {cur("StartRotation")};
                        m.f = {num("bInheritParent", 0)};
                        break;
                    case FxModule::ModelSpinRate:
                        m.c = {cur("StartRotationRate")};
                        break;
                    case FxModule::ModelSpinRateOverLife:
                        m.c = {cur("LifeMultiplier")};
                        break;
                    case FxModule::SubImage:
                        m.c = {cur("SubImageIndex")};
                        break;
                    case FxModule::Parameters:
                        for (int k = 0; k < 4; k++) {
                            const std::string b = "DynamicParams[" + std::to_string(k) + "].";
                            m.c.push_back(cur(b + "ParamValue"));
                            m.f.push_back(num(b + "bUseEmitterTime", 0));
                            m.f.push_back(num(b + "bSpawnTimeOnly", 0));
                            for (const auto& [name, x] : p)
                                if (name.starts_with(b + "ParamValue@") && !x.first.empty())
                                    m.driven.push_back({size_t(k), name.substr(b.size() + 11), x.first});
                        }
                        break;
                    case FxModule::Offset:
                        m.c = {cur("CameraOffset")};
                        m.f = {num("bSpawnTimeOnly", 0), ends(txt("UpdateMethod"), "Additive") ? 1.f
                            : ends(txt("UpdateMethod"), "Scalar") ? 2.f : 0.f};
                        break;
                    case FxModule::Pivot:
                        if (const auto i = p.find("PivotOffset"); i != p.end() && i->second.first.size() > 1) {
                            e.pivot[0] = i->second.first[0];
                            e.pivot[1] = i->second.first[1];
                        }
                        continue;
                    case FxModule::Axis:
                        {
                            const std::string a = txt("LockAxisFlags");
                            int k = 0;
                            for (const char* q : {"EPAL_X", "EPAL_Y", "EPAL_Z", "EPAL_NEGATIVE_X", "EPAL_NEGATIVE_Y",
                                "EPAL_NEGATIVE_Z", "EPAL_ROTATE_X", "EPAL_ROTATE_Y", "EPAL_ROTATE_Z"})
                                if (k++; a == q) e.axis = k;
                            continue;
                        }
                    case FxModule::Orbit:
                        m.c = {cur("OffsetAmount"), cur("RotationAmount"), cur("RotationRateAmount")};
                        break;
                    default:
                        break;
                }
                e.mods.push_back(std::move(m));
            }
        }
    }
    places.resize(l.count(84));
    for (auto& q : places) {
        q.action = l.text();
        q.system = l.one<int>();
        failure(q.system < 0 || size_t(q.system) >= systems.size());
        q.point = l.text();
        l.copy(&q.local.t, 12);
        l.copy(&q.local.r, 16);
        l.copy(&q.local.s, 12);
        q.zoom = l.one<int>();
        q.minError = l.one<float>();
        q.maxError = l.one<float>();
        q.errorType = l.one<int>();
        q.vanishes = l.one<int>();
        q.unmirrored = q.vanishes & 32768;
        q.inCamera = l.one<int>() != 0;
        q.order = l.one<int>();
        q.group = l.one<int>();
        q.lag = l.one<float>();
    }
    replaced.resize(l.count(4));
    for (auto& t : replaced) t = l.text();
    glows.resize(l.count(20));
    for (auto& b : glows) {
        b.action = l.text();
        if (const size_t k = b.action.find('+'); k != b.action.npos) {
            const std::string c = b.action.substr(k + 1);
            b.entry = c == "l" ? 1 : c == "m" ? 2 : 4;
            b.action.resize(k);
        }
        if (const size_t k = b.action.find('@'); k != b.action.npos) {
            b.kills = std::atoi(b.action.c_str() + k + 1);
            b.action.resize(k);
        }
        b.mat = l.one<int>();
        b.where = l.one<int>();
        failure(b.where < 0 || b.where > 4);
        b.turn = l.one<int>();
        b.times = l.one<int>();
        b.cuts = l.one<int>();
        b.step = l.one<float>();
        b.frames = l.one<int>();
        b.tam = l.one<int>();
        failure(b.mat < 0 || size_t(b.mat) >= materials || !(b.step > 0) || b.frames < 1 || b.tam < 1
            || size_t(b.frames) > (l.b.size() - l.p) / 4 / size_t(b.tam));
        b.n.resize(size_t(b.frames) * size_t(b.tam));
        l.copy(b.n.data(), b.n.size() * 4);
        b.end.resize(size_t(b.tam));
        l.copy(b.end.data(), b.end.size() * 4);
        b.output = l.one<int>();
        failure(b.output < 0 || size_t(b.output) > (l.b.size() - l.p) / 4 / size_t(b.tam));
        b.exits.resize(size_t(b.output) * size_t(b.tam));
        l.copy(b.exits.data(), b.exits.size() * 4);
        b.moves.resize(size_t(b.tam));
        l.copy(b.moves.data(), b.moves.size());
    }
    for (FxGlow& b : glows) b.findSweep();
    byKills = std::ranges::any_of(glows, [](const FxGlow& b) { return b.kills > 0; });
    player.clear();
    for (const FxGlow& b : glows)
        if (b.action.starts_with(names::kPlayerPrefix)) player = b.action;
    cases.clear();
    for (const FxGlow& b : glows) cases[{b.action, b.mat, b.where}] |= b.entry ? b.entry : 8;
    // Numbers that depend on the rolled color: those that end up different from one result to another.
    for (FxGlow& b : glows)
        if (b.cuts >= 0) {
            std::vector<unsigned char> differs(size_t(b.tam));
            bool found = false;
            for (const FxGlow& o : glows)
                if (o.cuts >= 0 && o.action == b.action && o.mat == b.mat && o.where == b.where && o.tam == b.tam)
                    for (size_t c = 0; c < differs.size(); c++)
                        if (std::abs(o.end[c] - b.end[c]) > 1e-5f) differs[c] = 1, found = true;
            if (found) b.tints = std::move(differs);
        }
    swap_ = false;
    for (const FxGlow& b : glows)
        if (b.action == names::kVariantSwap) {
            swap_ = true;
            swapAt = float(b.cuts) * b.step;
        }
    if (skin) {
        states = l.one<int>();
        failure(states < 1 || states > 16);
        picks = l.one<int>();
        failure(picks < 0 || picks > 2);
        remaps.resize(l.count(24));
        for (Remap& r : remaps) {
            r.action = l.text();
            r.state = l.one<int>();
            r.from = l.one<float>();
            r.until = l.one<float>();
            r.mat = l.one<int>();
            r.per = l.one<int>();
            failure(r.mat < 0 || r.per < -1 || size_t(r.mat) >= materials || r.per >= int(materials));
        }
    }
}

// Of the recordings of the same action, the one that applies to the current situation. A missing one equals another: leading and
// aiming falls back to leading, and the others to the common one.
bool WeaponEffects::valid(const FxGlow& b) const {
    const auto i = cases.find({b.action, b.mat, b.where});
    const int has = i == cases.end() ? 8 : i->second;
    const bool aimed = b.action == names::kKillPulse ? aimedKill : sight;  // the flash is the one of the moment of the kill
    return b.entry == (mvp && aimed && (has & 4) ? 4 : mvp && (has & 1) ? 1 : !mvp && aimed && (has & 2) ? 2 : 0);
}

int WeaponEffects::recordedKills(const std::string& action, int kills) const {
    int k = 0;
    if (!byKills) return k;
    for (const FxGlow& b : glows)
        if (b.kills > k && b.kills <= kills && b.action == action) k = b.kills;
    return k;
}

// The color that comes on the next inspection: any but the one already on the weapon, as the game does. The factory color is the
// last in the list.
void WeaponEffects::pick(unsigned n) {
    if (const auto i = playerColor.find(player); !player.empty() && i != playerColor.end()) color = i->second;
    int k = 1, queue = 1;
    for (const FxGlow& b : glows)
        if (!b.rolled()) {
            k = std::max(k, b.times);
            queue = std::max(queue, -b.times);
        }
    if (queue > 1) {
        turn = (color + 1) % queue;
        return;
    }
    if (k < 2) {
        turn = 0;
        return;
    }
    const int c = color < 0 ? k - 1 : color;
    turn = (c + 1 + int(n % unsigned(k - 1))) % k;
}

// Which material applies now in place of each one. State: the ORA variant; in skins that only declare states without swapping
// between them, the first.
void WeaponEffects::dress(size_t materials, const std::string& action0, float t0, const std::string& shot, float tShot) {
    const bool follows = action0.empty() && !remaining.empty();
    const std::string& action = follows ? remaining : action0;
    const float t = follows ? tRemaining : t0;
    if (action0 != names::kInspect || t0 < .2f) rolled_ = false;
    else if (picks == 2 && !rolled_) {
        rolled_ = true;
        rollPaint(unsigned(std::chrono::steady_clock::now().time_since_epoch().count() / 1000));
    }
    wears.clear();
    if (remaps.empty()) return;
    wears.resize(materials);
    for (size_t i = 0; i < materials; i++) wears[i] = int(i);
    const auto sign = [&](const Remap& a) {
        return std::ranges::any_of(remaps, [&](const Remap& b) { return b.action == names::kPhrase && b.mat == a.per; });
    };
    for (const Remap& r : remaps)
        if (r.action.empty() && (r.state < 0 || r.state == (byKill_ && state != isNew && sign(r) ? isNew : state)))
            wears[size_t(r.mat)] = r.per;
    if (killed > 0)
        for (const Remap& r : remaps)
            if (r.action == names::kKilledSound) wears[size_t(r.mat)] = r.per;
    if (mvp)
        for (const Remap& r : remaps)
            if (r.action == "mvp") wears[size_t(r.mat)] = r.per;
    for (const Remap& r : remaps)
        if (!r.action.empty() && (r.state < 0 || r.state == state)) {
            const float q = r.action == action ? t : r.action == shot && tShot < 90 ? tShot : -1;
            if (q >= r.from && (r.until > 0 ? q < r.until : r.action == action)) wears[size_t(r.mat)] = r.per;
        }
}

void FxGlow::findSweep() {
    sweeps = false;
    for (size_t c = 0; c < size_t(tam) && !sweeps; c++) {
        // how far it came in small steps, always in the same direction
        float came = 0;
        for (int k = 1; k <= frames && !sweeps; k++) {
            const float d = (k < frames ? n[size_t(k * tam) + c] : end[c]) - n[size_t((k - 1) * tam) + c];
            if (std::abs(d) >= kJump && d * came < 0 && std::abs(came) >= kJump) sweeps = true;
            came = std::abs(d) >= kJump || d * came < 0 ? 0 : came + d;
        }
    }
}

// Puts the current numbers into each material. What an action wrote stays until another writes over it; when it ends, it follows
// the exit path the game's logic dictates.
void WeaponEffects::applyGlows(ID3D11DeviceContext* x, std::vector<Paint>& pin, const std::string& action0, float t0,
    const std::string& shot, float tShot, int kills, float interval) {
    if (glows.empty()) return;
    for (Paint& p : pin) {
        p.alive = false;
        for (bool& g : p.aliveG) g = false;
    }
    Microsoft::WRL::ComPtr<ID3D11Device> d;
    x->GetDevice(&d);
    using Target = std::pair<int, int>;
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(now - clock).count(), 0.f, .1f);
    clock = now;
    const auto normal = [&](const Target& m) -> const std::vector<float>& { const Paint& p = pin[size_t(m.first)];
        return m.second ? p.normalG[m.second - 1] : p.normal; };
    const auto suits = [&](const FxGlow& b) {
        return pin[size_t(b.mat)].exists && size_t(b.tam) <= normal({b.mat, b.where}).size()
            && b.kills == (b.action == previousAction ? actionKills : recordedKills(b.action, kills));
    };
    const auto place = [&](const FxGlow& b) -> Stays& {
        Stays& f = stays[{b.mat, b.where}];
        if (f.v.empty()) f.v = normal({b.mat, b.where});
        return f;
    };
    const auto writes = [&](const FxGlow& b, size_t c) { return b.moves[c] || b.end[c] != normal({b.mat, b.where})[c]; };
    const auto read = [](const std::vector<float>& n, int tam, int frames, float q, size_t c, int cuts) {
        q = std::clamp(q, 0.f, float(frames - 1));
        const size_t i = size_t(q), k = std::min(i + 1, size_t(frames - 1));
        const float j = cuts >= 0 && int(i) + 1 == cuts ? 0.f : q - float(i), v = n[i * size_t(tam) + c];
        return v + (n[k * size_t(tam) + c] - v) * j;
    };
    // where a sweep goes back, the recording has no middle: the frame before the jump holds
    const auto held = [](const FxGlow& b, float q, size_t c) {
        const int i = std::clamp(int(q), 0, b.frames - 1), k = std::min(i + 1, b.frames - 1);
        return b.sweeps && std::abs(b.n[size_t(k * b.tam) + c] - b.n[size_t(i * b.tam) + c]) >= FxGlow::kJump ? std::floor(q) : q;
    };
    // the inspection brings the new color; the rest uses the one on the weapon (-1: the factory one)
    const auto ofTurn = [&](const FxGlow& b) {
        return std::abs(b.times) < 2 || b.turn == (b.rolled() ? drawTurn : b.action == names::kInspect ? turn : color);
    };
    // Collection whose variant stays with the player (Dolmir): a swap made on another weapon already applies to this one.
    if (!player.empty())
        if (const auto i = playerColor.find(player); i != playerColor.end() && i->second != color) {
            color = i->second;
            for (const FxGlow& b : glows)
                if (b.action == names::kInspect && b.turn == color && std::abs(b.times) > 1 && suits(b)) {
                    Stays& f = place(b);
                    for (size_t c = 0; c < size_t(b.tam); c++)
                        if (writes(b, c)) f.v[c] = b.end[c];
                    f.exits = nullptr;
                }
        }
    // A sweep that already crossed the whole weapon goes back to its start at once, as in the game. Sliding back, it crossed the
    // weapon again: the white blink at the end of the Kuronami equip.
    const auto swept = [&](const FxGlow& b, float q, size_t c) {
        const float last = b.n[size_t(b.frames - 1) * size_t(b.tam) + c];
        if (last == b.end[c] || std::abs(read(b.n, b.tam, b.frames, q, c, -1) - last) > 1e-3f) return false;
        for (int k = 0; k < b.frames; k++)
            if (std::abs(b.n[size_t(k * b.tam) + c] - last) > 1e-3f) return true;
        return false;
    };
    std::map<Target, std::vector<char>> restarts;
    // What the kills decide is not left behind by an action: the next kill has to be able to change it.
    const auto ofKills = [&](const Target& m, size_t c) {
        return std::ranges::any_of(glows, [&](const FxGlow& b) {
            if (b.action != names::kKillSoft || Target{b.mat, b.where} != m || c >= size_t(b.tam)) return false;
            for (int k = 0; k < b.frames; k++)
                if (b.n[size_t(k * b.tam) + c] != normal(m)[c]) return true;
            return false;
        });
    };
    // An action ended or was cut by another: each material leaves from the value it was at.
    const auto complete = [&](const std::string& name, float when) {
        for (const FxGlow& b : glows)
            if (b.action == name && suits(b) && ofTurn(b)) {
                Stays& f = place(b);
                const float q = when / b.step;
                if (b.cuts >= 0 && q >= float(b.cuts)) color = b.turn;
                else if (b.cuts >= 0)
                    continue;
                f.from = f.v;
                std::vector<char>& back = restarts[{b.mat, b.where}];
                back.resize(f.v.size());
                for (size_t c = 0; c < size_t(b.tam); c++) if (swept(b, q, c)) back[c] = 1;
                for (size_t c = 0; c < size_t(b.tam); c++)
                    if (writes(b, c) || read(b.n, b.tam, b.frames, q, c, -1) != normal({b.mat, b.where})[c]) {
                        f.from[c] = read(b.n, b.tam, b.frames, held(b, q, c), c, b.cuts);
                        f.v[c] = b.kills && ofKills({b.mat, b.where}, c) ? normal({b.mat, b.where})[c] : b.end[c];
                    }
                f.exits = b.output > 0 ? &b : nullptr;
                f.t = 0;
            }
    };
    // Natural end of equipping or reloading: the material's timeline continues.
    const bool fired = tShot + 1e-4f < tPreviousShot;
    const auto glowsOnShot = [&] {
        return std::ranges::any_of(glows, [&](const FxGlow& b) { return b.action == shot && suits(b); });
    };
    if (!action0.empty() || rested || (fired && glowsOnShot())) remaining.clear();
    else if (remaining.empty() && !previousAction.empty() && (lives || previousAction == names::kEquip || previousAction.starts_with(names::kReload))) {
        remaining = previousAction;
        tRemaining = tBefore;
    }
    if (!remaining.empty()) {
        tRemaining += dt;
        float end = 0;
        for (const FxGlow& b : glows)
            if (b.action == remaining && suits(b) && ofTurn(b)) end = std::max(end, float(b.frames - 1) * b.step);
        if (tRemaining >= end) remaining.clear();
    }
    const std::string action = remaining.empty() ? action0 : remaining;
    const float t = remaining.empty() ? t0 : tRemaining;
    const bool turned = action != previousAction || t + 1e-4f < tBefore, drawn = turned && action == names::kEquip;
    // ORA sign: another phrase each time the weapon is drawn and on each kill. Only the textures change; the animated numbers are
    // those of the current material.
    if (drawn || tKill < tKillBefore || phrase < 0) {
        int n = 0;
        for (const Remap& r : remaps)
            if (r.action == names::kPhrase) n = std::max(n, r.state + 1);
        if (n > 1) {
            const unsigned s = unsigned(std::chrono::steady_clock::now().time_since_epoch().count() / 1000);
            phrase = phrase < 0 ? int(s % unsigned(n)) : (phrase + 1 + int(s % unsigned(n - 1))) % n;
            for (const Remap& r : remaps)
                if (r.action == names::kPhrase && r.state == phrase && r.per >= 0)
                    for (int q = 0; q < 2; q++) {
                        auto& a = pin[size_t(r.mat)].side[q];
                        const auto& b = pin[size_t(r.per)].side[q];
                        if (a.nTex == b.nTex) std::copy(std::begin(b.tex), std::end(b.tex), std::begin(a.tex));
                    }
        } else phrase = 0;
    }
    tKillBefore = tKill;
    if (drawn)
        // the permanent effect spawns again each time the weapon is drawn: the ORA word starts from zero instead of flipping mid
        // gesture
        elapsed = 0;
    if (drawn) {
        // what the game rolls when drawing (BlastX paper)
        char f[8]{};
        size_t n = 0;
        getenv_s(&n, f, "VAL_ROLL");
        drawTurn = n ? std::atoi(f) % 20 : int(std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 20);
    }
    const std::string left = previousAction;
    if (turned) {
        if (!previousAction.empty()) {
            complete(previousAction, tBefore);
            if (!player.empty() && color >= 0) playerColor[player] = color;
        }
        previousAction = action;
        actionKills = recordedKills(action, kills);
    }
    if (std::exchange(rested, false))
        for (auto& [m, f] : stays) f.exits = nullptr;
    tBefore = t;
    if (tShot + 1e-4f < tPreviousShot)
        for (auto& [m, f] : stays)
            if (f.exits && f.exits->action == shot) f.exits = nullptr;
    tPreviousShot = tShot;
    std::map<Target, std::vector<float>> sum;
    for (auto& [m, f] : stays) {
        std::vector<float> v = f.v;
        if (f.exits) {
            // the deviation of whoever was cut midway fades in 0.1 s
            f.t += dt;
            const FxGlow& b = *f.exits;
            const float q = f.t / b.step;
            if (q >= float(b.output)) f.exits = nullptr;
            else {
                const float vanishes = std::max(0.f, 1 - q / 4);
                for (size_t c = 0; c < size_t(b.tam); c++)
                    if (writes(b, c) || b.exits[c] != b.end[c]) {
                        const float s0 = read(b.exits, b.tam, b.output, q, c, -1);
                        v[c] = s0 + (f.from[c] - b.exits[c]) * vanishes;
                    }
            }
        }
        sum[m] = std::move(v);
    }
    // Permanent effect cycle: always running, counted since the weapon was drawn. The actions, right below, only write over what
    // they touch.
    if (drawn) tLoop = 0;
    else tLoop += dt;
    for (const FxGlow& b : glows)
        if (b.action == names::kLoop && suits(b) && b.frames > 1) {
            std::vector<float>& v = sum.try_emplace({b.mat, b.where}, normal({b.mat, b.where})).first->second;
            const float q = std::fmod(tLoop / b.step, float(b.frames - 1));
            for (size_t c = 0; c < size_t(b.tam); c++)
                if (b.moves[c]) v[c] = read(b.n, b.tam, b.frames, q, c, -1);
        }
    if (smoothCount > float(kills)) smoothCount = float(kills);
    // the value goes from the previous kill to the new one in 0.6 s (time chosen by us)
    smoothCount = std::min(float(kills), std::max(smoothCount, float(kills) - 1) + dt / .6f);
    std::map<Target, bool> ofAction, hot;
    for (const FxGlow& b : glows)
        if (b.action == names::kBurst && suits(b) && ofTurn(b)) hot[{b.mat, b.where}] = true;
    if (!hot.empty()) {
        const auto each = [&](auto&& f) {
            for (const FxGlow& b : glows)
                if (b.action == names::kBurst && suits(b) && ofTurn(b)) f(b);
        };
        const auto valid = [&](const FxGlow& b, int which, float q, size_t c) {
            if (b.moves[c] == 2) q = std::floor(q);
            return which == 1 ? read(b.n, b.tam, b.frames, q, c, -1) : which == 2
                && b.output > 0 ? read(b.exits, b.tam, b.output, q, c, -1) : b.end[c];
        };
        float step = .05f;
        int nRises = 1, nDescends = 1;
        each([&](const FxGlow& b) {
            step = b.step;
            nRises = std::max(nRises, b.frames);
            nDescends = std::max(nDescends, b.output);
        });
        // Frame of the other recording most similar to what is on the weapon now: whoever releases midway through the rise
        // descends from there, without a jump.
        const auto similar = [&](int which, int n) {
            int m = 0;
            float smallest = 1e30f;
            for (int k = 0; k < n; k++) {
                float e = 0;
                each([&](const FxGlow& b) {
                    for (size_t c = 0; c < size_t(b.tam); c++)
                        if (b.moves[c]) {
                            const float d = valid(b, which, float(k), c) - valid(b, heat, qHeat, c);
                            e += d * d;
                        }
                });
                if (e < smallest - 1e-6f) smallest = e, m = k;
            }
            return m;
        };
        const bool now1 = lives ? tHit < float(nRises) * step : tShot < std::max(interval, .05f) * 1.15f;
        tHit += dt;
        if (now1 && heat != 1) {
            qHeat = heat ? float(similar(1, nRises)) : 0;
            heat = 1;
        } else if (!now1 && heat == 1) {
            const int k = similar(2, nDescends);
            int full = 0;
            bool equal = true;
            while (full + 1 < nDescends && equal) {
                each([&](const FxGlow& b) {
                    for (size_t c = 0; c < size_t(b.tam); c++)
                        if (b.moves[c] && std::abs(valid(b, 2, float(full + 1), c) - valid(b, 2, 0, c)) > 1e-4f)
                            equal = false;
                });
                if (equal) full++;
            }
            qHeat = float(k);
            heatWait = k > full ? float(full) * step : 0;
            heat = 2;
        }
        if (heat == 1) qHeat = std::min(qHeat + dt / step, float(nRises - 1));
        else if (heat == 2) {
            if (heatWait > 0) heatWait -= dt;
            else qHeat += dt / step;
            if (qHeat >= float(nDescends)) heat = 0;
        }
        heated = heat == 1 ? 1.f : heat == 2 ? 1 - std::min(1.f, qHeat / float(nDescends)) : 0.f;
        if (heat)
            each([&](const FxGlow& b) {
                std::vector<float>& v = sum.try_emplace({b.mat, b.where}, normal({b.mat, b.where})).first->second;
                for (size_t c = 0; c < size_t(b.tam); c++)
                    if (b.moves[c]) v[c] = valid(b, heat, qHeat, c);
            });
    }
    std::map<Target, std::vector<char>> counted;
    for (const FxGlow& b : glows) {
        const Target target{b.mat, b.where};
        if (!suits(b) || !valid(b)) continue;
        const bool tally = b.action.starts_with(names::kKillCount), e = !tally && b.action == action,
            g = b.action == names::kVariantSwap ? tSwap < 90 : b.action == names::kCrown ? mvp
            && tCrown < 90 : b.action == names::kKillPulse && tKill < 90, f = !tally && !e && !g && b.action == shot
            && tShot < 90;
        if (!tally && !e && !f && !g) continue;
        if (g) {
            const float q = (b.action == names::kVariantSwap ? tSwap : b.action == names::kCrown ? tCrown : tKill) / b.step;
            if (q > float(b.frames - 1)) continue;
            const std::vector<float>& nm = normal(target);
            std::vector<float>& v = sum.try_emplace(target, nm).first->second;
            for (size_t c = 0; c < size_t(b.tam); c++) {
                const float z = read(b.n, b.tam, b.frames, q, c, b.cuts);
                if (b.moves[c] || z != nm[c]) v[c] = z;
            }
            continue;
        }
        if (!ofTurn(b)) continue;
        if (f && (ofAction[target] || hot.contains(target))) continue;
        const std::vector<float>& nm = normal(target);
        const auto [where, inserted] = sum.try_emplace(target, nm);
        std::vector<float>& v = where->second;
        const float q = tally ? b.action == names::kKillCount ? float(kills) : smoothCount : (e ? t : tShot) / b.step;
        if (f && q >= float(b.frames - 1)) {
            if (Stays& k = place(b); q < float(b.frames - 1) + 8)
                for (size_t c = 0; c < size_t(b.tam); c++)
                    if (writes(b, c)) k.v[c] = b.end[c];
            if (q - float(b.frames - 1) >= float(b.output)) continue;
            for (size_t c = 0; c < size_t(b.tam); c++)
                if (writes(b, c)) v[c] = read(b.exits, b.tam, b.output, q - float(b.frames - 1), c, -1);
            continue;
        }
        const bool fresh = b.cuts >= 0 && e && q >= float(b.cuts);
        // Before the cut the inspection was recorded with the factory color. With another color on the weapon, its color applies
        // in the same brightness proportion.
        if (b.cuts >= 0 && !fresh && color >= 0 && !b.tints.empty()) {
            const std::vector<float>& has = place(b).v;
            for (size_t group = 0; group < size_t(b.tam); group += 4) {
                float z1 = 0, n1 = 0;
                const size_t until = std::min(group + 4, size_t(b.tam));
                for (size_t c = group; c < until; c++)
                    if (b.tints[c]) {
                        z1 += std::abs(read(b.n, b.tam, b.frames, q, c, b.cuts));
                        n1 += std::abs(nm[c]);
                    }
                const float k = n1 > 1e-5f ? z1 / n1 : 1.f;
                for (size_t c = group; c < until; c++) {
                    const float z = read(b.n, b.tam, b.frames, q, c, b.cuts);
                    if (b.tints[c]) v[c] = has[c] * k;
                    else if (z != nm[c])
                        v[c] = z;
                }
            }
            ofAction[target] = true;
            continue;
        }
        // Without a recording of their own with kills, the actions come from zero kills. Where the action only repeats the factory
        // value from start to end, what the kill count set applies (the Divergence drawing).
        std::vector<char>* pos = nullptr;
        if (tally) {
            pos = &counted[target];
            pos->resize(nm.size());
        } else if (e)
            if (const auto i = counted.find(target); i != counted.end()) pos = &i->second;
        const auto still = [&](size_t c) {
            for (int k = 0; k < b.frames; k++)
                if (b.n[size_t(k * b.tam) + c] != nm[c]) return false;
            return true;
        };
        for (size_t c = 0; c < size_t(b.tam); c++) {
            const float z = read(b.n, b.tam, b.frames, b.moves[c] == 2 ? std::floor(q) : e ? held(b, q, c) : q, c,
                b.cuts);
            if (tally && z != nm[c]) (*pos)[c] = 1;
            if (!tally && !b.kills && pos && (*pos)[c] && z == nm[c] && still(c)) continue;
            if (tally ? z != nm[c] : b.cuts >= 0 && !fresh ? z != nm[c] : b.moves[c] || z != nm[c]) v[c] = z;
        }
        if (e) ofAction[target] = true;
    }
    for (const FxGlow& b : glows)
        if (b.action == names::kShotError && suits(b) && b.frames == 2) {
            std::vector<float>& v = sum.try_emplace({b.mat, b.where}, normal({b.mat, b.where})).first->second;
            for (size_t c = 0; c < size_t(b.tam); c++)
                if (b.moves[c]) v[c] = read(b.n, b.tam, b.frames, shotError, c, -1);
        }
    if (turned || fired) {
        deviation.clear();
        if (!drawn)
            for (const auto& [m, a] : shows) {
                std::vector<float>& v = sum.try_emplace(m, normal(m)).first->second;
                std::vector<float> delta(v.size());
                bool found = false;
                for (size_t c = 0; c < v.size(); c++) {
                    delta[c] = a[c] - v[c];
                    found |= delta[c] != 0;
                }
                if (const auto i = restarts.find(m); i != restarts.end())
                    for (size_t c = 0; c < v.size() && c < i->second.size(); c++)
                        if (i->second[c]) delta[c] = 0;
                if (turned && std::ranges::any_of(glows, [&](const FxGlow& b) {
                        return b.sweeps && Target{b.mat, b.where} == m && !b.action.empty() && (b.action == left || b.action == action);
                    })) continue;
                // digits do not slide from one value to the other
                for (const FxGlow& b : glows)
                    if (Target{b.mat, b.where} == m && suits(b))
                        for (size_t c = 0; c < size_t(b.tam); c++)
                            if (b.moves[c] == 2) delta[c] = 0;
                if (found) deviation[m] = std::move(delta);
            }
        tDeviation = 0;
        deviationDuration = fired ? .08f : .15f;
    } else tDeviation += dt;
    if (tDeviation < deviationDuration) {
        const float x1 = tDeviation / deviationDuration, k = 1 - x1 * x1 * (3 - 2 * x1);
        for (const auto& [m, delta] : deviation) {
            std::vector<float>& v = sum.try_emplace(m, normal(m)).first->second;
            for (size_t c = 0; c < v.size(); c++) v[c] += delta[c] * k;
        }
    } else deviation.clear();
    for (const FxGlow& b : glows)
        if (b.action.starts_with(names::kPendulum) && suits(b) && b.frames == 2) {
            std::vector<float>& v = sum.try_emplace({b.mat, b.where}, normal({b.mat, b.where})).first->second;
            const float q = (hangs[b.action == names::kPendulumY] + 90) / 180;
            for (size_t c = 0; c < size_t(b.tam); c++)
                if (b.moves[c]) v[c] = read(b.n, b.tam, b.frames, q, c, -1);
        }
    shows = sum;
    elapsed += dt;
    for (const FxGlow& b : glows)
        if (b.action == names::kRunning && suits(b)) {
            std::vector<float>& v = sum.try_emplace({b.mat, b.where}, normal({b.mat, b.where})).first->second;
            for (size_t c = 0; c < size_t(b.tam); c++) v[c] += b.n[c] * elapsed;
        }
    for (const auto& [m, n] : sum) {
        Paint& p = pin[size_t(m.first)];
        auto& living = m.second ? p.livingG[m.second - 1] : p.living;
        if (!living) {
            const CD3D11_BUFFER_DESC bd(UINT(n.size() * 4), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC,
                D3D11_CPU_ACCESS_WRITE);
            if (FAILED(d->CreateBuffer(&bd, nullptr, &living))) continue;
        }
        D3D11_MAPPED_SUBRESOURCE r;
        if (FAILED(x->Map(living.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &r))) continue;
        std::memcpy(r.pData, n.data(), n.size() * 4);
        x->Unmap(living.Get(), 0);
        (m.second ? p.aliveG[m.second - 1] : p.alive) = true;
    }
}
