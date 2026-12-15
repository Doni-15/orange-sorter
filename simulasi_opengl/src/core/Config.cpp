#include "core/Config.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>

namespace sim {

using json = nlohmann::json;

static bool readJsonFile(const std::string& path, json& out, std::string& errOut) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        errOut = "Cannot open config file: " + path;
        return false;
    }
    try {
        ifs >> out;
    } catch (const std::exception& e) {
        errOut = "JSON parse error in " + path + ": " + e.what();
        return false;
    }
    return true;
}

bool AppConfig::loadFromDir(const std::string& configDir, std::string& errOut) {
    json jg, jm, jc, js;
    if (!readJsonFile(configDir + "/geometry.json", jg, errOut)) return false;
    if (!readJsonFile(configDir + "/materials.json", jm, errOut)) return false;
    if (!readJsonFile(configDir + "/components.json", jc, errOut)) return false;
    if (!readJsonFile(configDir + "/simulation.json", js, errOut)) return false;

    try {
        geom.designRevision = jg["meta"]["design_revision"].get<std::string>();
        geom.sourceFigma    = jg["meta"]["source_figma"].get<std::string>();

        const auto& mt = jg["materials_thickness"];
        geom.tPly     = mt["plywood_mm"].get<float>();
        geom.tPlyTol  = mt["plywood_tol_mm"].get<float>();
        geom.tAcr     = mt["acrylic_mm"].get<float>();
        geom.tLiner   = mt["liner_mm"].get<float>();
        geom.tEva     = mt["eva_foam_mm"].get<float>();
        geom.tMending = mt["mending_plate_mm"].get<float>();

        const auto& env = jg["envelope"];
        geom.baseW       = env["baseboard_w_mm"].get<float>();
        geom.baseD       = env["baseboard_d_mm"].get<float>();
        geom.maxH        = env["max_height_mm"].get<float>();
        geom.fruitXMin   = env["fruit_bay_x_min_mm"].get<float>();
        geom.fruitXMax   = env["fruit_bay_x_max_mm"].get<float>();
        geom.fruitClearW = env["fruit_bay_clear_w_mm"].get<float>();
        geom.xCenter     = env["centerline_x_mm"].get<float>();
        geom.elecXMin    = env["elec_bay_x_min_mm"].get<float>();
        geom.elecXMax    = env["elec_bay_x_max_mm"].get<float>();
        geom.elecClearW  = env["elec_bay_clear_w_mm"].get<float>();

        const auto& rp = jg["ramp"];
        geom.ramp.angleDeg   = rp["angle_deg"].get<float>();
        geom.ramp.yLip       = rp["y_lip_mm"].get<float>();
        geom.ramp.zLip       = rp["z_lip_liner_top_mm"].get<float>();
        geom.rampYRear       = rp["y_rear_mm"].get<float>();
        geom.rampHorizSpan   = rp["horiz_span_mm"].get<float>();
        geom.rampSlopeLen    = rp["slope_length_mm"].get<float>();
        geom.rampCutLen      = rp["cut_length_mm"].get<float>();
        geom.rampDeckW       = rp["deck_width_mm"].get<float>();
        geom.cheekFrontH     = rp["cheek_front_h_mm"].get<float>();
        geom.cheekRearH      = rp["cheek_rear_h_mm"].get<float>();
        geom.cheekAboveLiner = rp["cheek_above_liner_mm"].get<float>();

        const auto& pv = jg["pvc_tunnel"];
        geom.pvcOD           = pv["od_mm"].get<float>();
        geom.pvcWall         = pv["wall_mm"].get<float>();
        geom.pvcID           = pv["id_mm"].get<float>();
        geom.pvcLen          = pv["length_mm"].get<float>();
        geom.pvcYFront       = pv["y_front_mm"].get<float>();
        geom.pvcYRear        = pv["y_rear_mm"].get<float>();
        geom.pvcFrontBevelDeg= pv["front_bevel_deg"].get<float>();
        geom.pvcTopCutLen    = pv["top_cutout_len_mm"].get<float>();
        geom.pvcTopCutW      = pv["top_cutout_width_mm"].get<float>();
        geom.pvcHcCutAngleDeg= pv.value("hc_cutout_angle_from_top_deg", 67.8f);
        geom.pvcSideAngleDeg = pv["side_cutout_angle_deg"].get<float>();
        geom.pvcSideCutW     = pv["side_cutout_w_mm"].get<float>();
        geom.pvcSideCutH     = pv["side_cutout_h_mm"].get<float>();
        geom.cradleW         = pv["cradle_w_mm"].get<float>();
        geom.cradleH         = pv["cradle_h_mm"].get<float>();
        geom.cradleY[0]      = pv["cradle_y_positions_mm"][0].get<float>();
        geom.cradleY[1]      = pv["cradle_y_positions_mm"][1].get<float>();
        geom.evaBaffleYFront = pv["eva_baffle_y_front_mm"].get<float>();

        const auto& sn = jg["sensors"];
        geom.sSensUpstream = sn["s_upstream_of_gate_mm"].get<float>();
        geom.ySensPlane    = sn["y_sensor_plane_mm"].get<float>();
        const auto& hc = sn["hcsr04"];
        geom.hcD0Perp     = hc["d0_perpendicular_mm"].get<float>();
        geom.hcElevAngleFromTopDeg = hc.value("elevation_angle_from_top_deg", 35.0f);
        geom.hcCapLen     = hc["cap_len_mm"].get<float>();
        geom.hcCapW       = hc["cap_w_mm"].get<float>();
        geom.hcCleatLen   = hc["cleat_len_mm"].get<float>();
        geom.hcCleatH     = hc["cleat_h_mm"].get<float>();
        geom.hcPcbW       = hc["pcb_w_mm"].get<float>();
        geom.hcPcbH       = hc["pcb_h_mm"].get<float>();
        geom.hcTransOD    = hc["transducer_od_mm"].get<float>();
        geom.hcTransPitch = hc["transducer_pitch_mm"].get<float>();
        geom.hcBeamHalfDeg= hc["beam_half_angle_deg"].get<float>();
        geom.hcDeadZone   = hc["dead_zone_mm"].get<float>();

        const auto& tc = sn["tcs34725"];
        geom.tcsAngleDeg  = tc["radial_angle_from_bottom_deg"].get<float>();
        geom.tcsSetback   = tc["radial_setback_mm"].get<float>();
        geom.tcsBrktW     = tc["bracket_w_mm"].get<float>();
        geom.tcsBrktH     = tc["bracket_h_mm"].get<float>();
        geom.tcsPcbW      = tc["pcb_w_mm"].get<float>();
        geom.tcsPcbH      = tc["pcb_h_mm"].get<float>();
        geom.tcsFovHalfDeg= tc["fov_half_angle_deg"].get<float>();

        const auto& s1 = jg["servo_s1_gate"];
        geom.s1YGate      = s1["y_gate_mm"].get<float>();
        geom.s1PivotX     = s1["pivot_x_mm"].get<float>();
        geom.s1ShaftH     = s1["shaft_h_above_liner_mm"].get<float>();
        geom.s1StopX      = s1["stopper_contact_x_mm"].get<float>();
        geom.s1StopBevelDeg = s1["stopper_bevel_deg"].get<float>();
        geom.s1BoomLen    = s1["boom_len_mm"].get<float>();
        geom.s1BoomH      = s1["boom_height_mm"].get<float>();
        geom.s1BoomVMin   = s1["boom_v_min_mm"].get<float>();
        geom.s1BoomVMax   = s1["boom_v_max_mm"].get<float>();
        geom.s1BoomMassG  = s1["boom_mass_g"].get<float>();
        geom.s1PinRadius  = s1.value("cradle_pin_radius_mm", 5.5f);
        geom.s1PinHalfSpan= s1.value("cradle_pin_half_span_mm", 14.0f);
        geom.s1PinProj    = s1.value("cradle_pin_proj_mm", 5.5f);
        geom.s1PinVMin    = s1.value("cradle_pin_v_min_mm", 8.0f);
        geom.s1PinVMax    = s1.value("cradle_pin_v_max_mm", 24.0f);
        geom.s1PostH      = s1["post_h_mm"].get<float>();
        geom.s1PostW      = s1["post_w_mm"].get<float>();
        geom.s1StopH      = s1["stopper_h_mm"].get<float>();
        geom.s1StopW      = s1["stopper_w_mm"].get<float>();
        geom.s1BodyL      = s1["body_l_mm"].get<float>();
        geom.s1BodyW      = s1["body_w_mm"].get<float>();
        geom.s1BodyH      = s1["body_h_mm"].get<float>();
        geom.s1AngClosed  = s1["angle_closed_deg"].get<float>();
        geom.s1AngOpen    = s1["angle_open_deg"].get<float>();
        geom.s1PwmClosed  = s1["pwm_closed_us"].get<int>();
        geom.s1PwmOpen    = s1["pwm_open_us"].get<int>();

        const auto& s2 = jg["servo_s2_guide"];
        geom.s2PivotX       = s2["pivot_x_mm"].get<float>();
        geom.s2PivotY       = s2["pivot_y_mm"].get<float>();
        geom.s2CrossW       = s2["gantry_crossbar_w_mm"].get<float>();
        geom.s2CrossD       = s2["gantry_crossbar_d_mm"].get<float>();
        geom.s2GantryYF     = s2["gantry_y_front_mm"].get<float>();
        geom.s2GantryYR     = s2["gantry_y_rear_mm"].get<float>();
        geom.s2GantryUnderH = s2["gantry_underside_h_mm"].get<float>();
        geom.s2GantryTopH   = s2["gantry_top_h_mm"].get<float>();
        geom.s2PostW        = s2["gantry_post_w_mm"].get<float>();
        geom.s2PostHFront   = s2["gantry_post_h_front_mm"].get<float>();
        geom.s2PostHRear    = s2["gantry_post_h_rear_mm"].get<float>();
        geom.s2CollarSize   = s2["collar_size_mm"].get<float>();
        geom.s2CollarBore   = s2["collar_bore_mm"].get<float>();
        geom.s2BodyL        = s2["body_l_mm"].get<float>();
        geom.s2BodyW        = s2["body_w_mm"].get<float>();
        geom.s2BodyH        = s2["body_h_mm"].get<float>();
        geom.s2ChuteLFront  = s2["chute_l_front_mm"].get<float>();
        geom.s2ChuteLRear   = s2["chute_l_rear_mm"].get<float>();
        geom.s2ChuteWallLen = s2["chute_wall_len_mm"].get<float>();
        geom.s2ChuteWallH   = s2["chute_wall_h_mm"].get<float>();
        geom.s2ChuteHoverH  = s2["chute_hover_h_mm"].get<float>();
        geom.s2ChuteThroatW = s2["chute_throat_inner_w_mm"].get<float>();
        geom.s2ChuteTipW    = s2["chute_tip_inner_w_mm"].get<float>();
        geom.s2TieBarW      = s2["tie_bar_w_mm"].get<float>();
        geom.s2TieBarD      = s2["tie_bar_d_mm"].get<float>();
        geom.s2DropTabH     = s2["drop_tab_h_mm"].get<float>();
        geom.s2DropTabW     = s2["drop_tab_w_mm"].get<float>();
        geom.s2AngW1        = s2["angle_w1_mentah_deg"].get<float>();
        geom.s2AngW2        = s2["angle_w2_setengah_deg"].get<float>();
        geom.s2AngW3        = s2["angle_w3_matang_deg"].get<float>();
        geom.s2PwmW1        = s2["pwm_w1_us"].get<int>();
        geom.s2PwmW2        = s2["pwm_w2_us"].get<int>();
        geom.s2PwmW3        = s2["pwm_w3_us"].get<int>();

        const auto& fg = jg["front_safety_guard"];
        geom.guardW      = fg["guard_w_mm"].get<float>();
        geom.guardSlopeL = fg["guard_slope_l_mm"].get<float>();
        geom.guardYF     = fg["guard_y_front_mm"].get<float>();
        geom.guardYR     = fg["guard_y_rear_mm"].get<float>();
        geom.guardHBot   = fg["guard_h_bot_mm"].get<float>();
        geom.guardPostH  = fg["post_h_mm"].get<float>();
        geom.guardPostW  = fg["post_w_mm"].get<float>();
        geom.guardPostYF = fg["post_y_front_mm"].get<float>();
        geom.guardPostYR = fg["post_y_rear_mm"].get<float>();
        geom.mendingH    = fg["mending_plate_h_mm"].get<float>();
        geom.mendingW    = fg["mending_plate_w_mm"].get<float>();

        const auto& dv = jg["lane_dividers"];
        geom.divX1     = dv["x_div1_mm"].get<float>();
        geom.divX2     = dv["x_div2_mm"].get<float>();
        geom.divYF     = dv["y_front_mm"].get<float>();
        geom.divYR     = dv["y_rear_mm"].get<float>();
        geom.divSlopeL = dv["slope_len_mm"].get<float>();
        geom.divH      = dv["height_mm"].get<float>();
        geom.divT      = dv["thickness_mm"].get<float>();

        const auto& bn = jg["bins"];
        geom.binOuterW = bn["outer_w_mm"].get<float>();
        geom.binOuterD = bn["outer_d_mm"].get<float>();
        geom.binOuterH = bn["outer_h_mm"].get<float>();
        geom.binWall   = bn["wall_mm"].get<float>();
        geom.binYF     = bn["y_front_mm"].get<float>();
        geom.binYR     = bn["y_rear_mm"].get<float>();
        geom.binZBot   = bn["z_bottom_mm"].get<float>();
        geom.bins.clear();
        for (const auto& it : bn["items"]) {
            BinSpec bs;
            bs.id = it["id"].get<std::string>();
            bs.name = it["name"].get<std::string>();
            bs.xMin = it["x_min_mm"].get<float>();
            bs.xMax = it["x_max_mm"].get<float>();
            bs.targetDeg = it["target_deg"].get<float>();
            geom.bins.push_back(bs);
        }

        const auto& el = jg["electronics_bay"];
        geom.elecPanelW = el["panel_w_mm"].get<float>();
        geom.elecPanelL = el["panel_l_mm"].get<float>();
        geom.elecYMin   = el["y_min_mm"].get<float>();
        geom.elecYMax   = el["y_max_mm"].get<float>();
        geom.oledPedW   = el["oled_pedestal_w_mm"].get<float>();
        geom.oledPedH   = el["oled_pedestal_h_mm"].get<float>();
        geom.oledTiltDeg= el["oled_tilt_deg"].get<float>();
        geom.esp32L     = el["esp32_l_mm"].get<float>();
        geom.esp32W     = el["esp32_w_mm"].get<float>();
        geom.bbL        = el["breadboard_l_mm"].get<float>();
        geom.bbW        = el["breadboard_w_mm"].get<float>();
        geom.oledPcb    = el["oled_pcb_mm"].get<float>();

        const auto& fr = jg["fruit_spec"];
        geom.fruitMinD = fr["min_diameter_mm"].get<float>();
        geom.fruitNomD = fr["nom_diameter_mm"].get<float>();
        geom.fruitMaxD = fr["max_diameter_mm"].get<float>();
        geom.fruitMinG = fr["min_mass_g"].get<float>();
        geom.fruitNomG = fr["nom_mass_g"].get<float>();
        geom.fruitMaxG = fr["max_mass_g"].get<float>();
        geom.sizeSmallMaxCm = fr["size_small_max_cm"].get<float>();
        geom.sizeMedMaxCm   = fr["size_medium_max_cm"].get<float>();

        const auto& tl = jg["tolerances"];
        geom.tolCut      = tl["cut_mm"].get<float>();
        geom.tolMount    = tl["mount_mm"].get<float>();
        geom.tolWarp     = tl["warp_mm"].get<float>();
        geom.tolServoDeg = tl["servo_angle_deg"].get<float>();
        geom.tolBinPos   = tl["bin_pos_mm"].get<float>();
        geom.minReqWC    = tl["min_required_wc_clearance_mm"].get<float>();

        // Materials
        materials.clear();
        for (auto it = jm["materials"].begin(); it != jm["materials"].end(); ++it) {
            MaterialDef md;
            const auto& v = it.value();
            md.color = glm::vec3(v["color"][0].get<float>(), v["color"][1].get<float>(), v["color"][2].get<float>());
            md.alpha = v["alpha"].get<float>();
            md.shininess = v["shininess"].get<float>();
            md.spec = v["spec"].get<float>();
            md.friction = v["friction"].get<float>();
            md.restitution = v["restitution"].get<float>();
            materials[it.key()] = md;
        }

        // Components
        components.clear();
        for (const auto& item : jc["components"]) {
            ComponentMeta cm;
            cm.partId       = item["part_id"].get<std::string>();
            cm.name         = item["name"].get<std::string>();
            cm.group        = item["group"].get<std::string>();
            cm.material     = item["material"].get<std::string>();
            cm.bomQty       = item["bom_qty"].get<int>();
            cm.dims         = item["dims"].get<std::string>();
            cm.function     = item["function"].get<std::string>();
            cm.assemblyStep = item["assembly_step"].get<int>();
            cm.status       = item["status"].get<std::string>();
            cm.explodeOffset= glm::vec3(item["explode"][0].get<float>(), item["explode"][1].get<float>(), item["explode"][2].get<float>());
            components[cm.partId] = cm;
        }

        // Simulation config
        const auto& ph = js["physics"];
        sim.fixedDt         = ph["fixed_dt_s"].get<float>();
        sim.gravity         = ph["gravity_mps2"].get<float>();
        sim.rollingFriction = ph["default_rolling_friction"].get<float>();
        sim.slidingFriction = ph["default_sliding_friction"].get<float>();
        sim.restitution     = ph["default_restitution"].get<float>();
        sim.jamSpeedThresh  = ph["jam_speed_threshold_mps"].get<float>();
        sim.jamTimeout      = ph["jam_timeout_s"].get<float>();

        const auto& sv = js["servos"];
        sim.s1SpeedDegS = sv["s1_speed_deg_per_s"].get<float>();
        sim.s2SpeedDegS = sv["s2_speed_deg_per_s"].get<float>();
        sim.s1MinDeg    = sv["s1_min_deg"].get<float>();
        sim.s1MaxDeg    = sv["s1_max_deg"].get<float>();
        sim.s2MinDeg    = sv["s2_min_deg"].get<float>();
        sim.s2MaxDeg    = sv["s2_max_deg"].get<float>();

        const auto& tm = js["timing_s"];
        sim.stabilizeS   = tm["stabilize_s"].get<float>();
        sim.colorSampleS = tm["color_sample_s"].get<float>();
        sim.sizeMeasureS = tm["size_measure_s"].get<float>();
        sim.guideSettleS = tm["guide_settle_s"].get<float>();
        sim.transitHoldS = tm["transit_hold_s"].get<float>();
        sim.resetS       = tm["reset_s"].get<float>();

        sim.presets.clear();
        for (const auto& pr : js["fruit_presets"]) {
            FruitPreset fp;
            fp.name       = pr["name"].get<std::string>();
            fp.diameterMm = pr["diameter_mm"].get<float>();
            fp.massG      = pr["mass_g"].get<float>();
            fp.category   = pr["category"].get<int>();
            fp.oblate     = pr["oblate"].get<float>();
            sim.presets.push_back(fp);
        }
    } catch (const std::exception& e) {
        errOut = std::string("Config field missing/invalid: ") + e.what();
        return false;
    }
    return true;
}

MaterialDef AppConfig::getMaterial(const std::string& name) const {
    auto it = materials.find(name);
    if (it != materials.end()) return it->second;
    return MaterialDef{};
}

ComponentMeta AppConfig::getComponent(const std::string& partId) const {
    auto it = components.find(partId);
    if (it != components.end()) return it->second;
    ComponentMeta m;
    m.partId = partId;
    m.name = partId;
    m.group = "Supporting Frame";
    return m;
}

} // namespace sim
