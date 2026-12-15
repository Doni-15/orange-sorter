#include "application/Application.hpp"
#include "mechanical/ModelBuilder.hpp"
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <filesystem>
#include <iostream>
#include <cmath>

namespace sim {

void Application::scrollCallback(GLFWwindow* win, double /*xoff*/, double yoff) {
    ImGui_ImplGlfw_ScrollCallback(win, 0.0, yoff);
    auto* app = static_cast<Application*>(glfwGetWindowUserPointer(win));
    if (app && !ImGui::GetIO().WantCaptureMouse) {
        app->pendingScrollY_ += static_cast<float>(yoff);
    }
}

void Application::mouseBtnCallback(GLFWwindow* win, int btn, int action, int mods) {
    ImGui_ImplGlfw_MouseButtonCallback(win, btn, action, mods);
    auto* app = static_cast<Application*>(glfwGetWindowUserPointer(win));
    if (!app || ImGui::GetIO().WantCaptureMouse) return;
    double mx, my;
    glfwGetCursorPos(win, &mx, &my);
    if (btn == GLFW_MOUSE_BUTTON_LEFT) {
        if (action == GLFW_PRESS) {
            app->pressX_ = mx;
            app->pressY_ = my;
        } else if (action == GLFW_RELEASE) {
            // Single click (< 5 px drag) -> Ray pick component or 2-point measure!
            if (std::hypot(mx - app->pressX_, my - app->pressY_) < 5.0) {
                app->handleViewportClick(static_cast<float>(mx), static_cast<float>(my));
            }
        }
    }
}

bool Application::init(const std::string& projectRoot, int width, int height) {
    projectRoot_ = projectRoot;
    winW_ = width;
    winH_ = height;

    std::string err;
    if (!cfg_.loadFromDir(projectRoot_ + "/config", err)) {
        std::cerr << "[ERROR] Config load failed: " << err << "\n";
        return false;
    }

    if (!glfwInit()) {
        std::cerr << "[ERROR] GLFW init failed.\n";
        return false;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    window_ = glfwCreateWindow(winW_, winH_, "Orange Sorter — 3D Engineering CAD Simulator (REV D-S v1.2-SIM | EC-01 + Multi-Class)", nullptr, nullptr);
    if (!window_) {
        std::cerr << "[ERROR] Failed to create OpenGL 3.3 Core window.\n";
        glfwTerminate();
        return false;
    }
    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1);
    glfwSetWindowUserPointer(window_, this);
    glfwSetScrollCallback(window_, scrollCallback);
    glfwSetMouseButtonCallback(window_, mouseBtnCallback);

    glewExperimental = GL_TRUE;
    GLenum glewErr = glewInit();
    // On Arch Linux Wayland+EGL, GLEW loads GL core symbols cleanly and may return GLEW_ERROR_NO_GLX_DISPLAY (4).
    if (glewErr != GLEW_OK && glewErr != GLEW_ERROR_NO_GLX_DISPLAY) {
        std::cerr << "[ERROR] GLEW init failed: " << glewGetErrorString(glewErr) << "\n";
        return false;
    }
    glGetError(); // clear any benign glewExperimental flag error
    std::cout << "[OpenGL] Renderer: " << (const char*)glGetString(GL_RENDERER)
              << " | Version: " << (const char*)glGetString(GL_VERSION) << "\n";

    if (!renderer_.init(projectRoot_ + "/assets/shaders", err)) {
        std::cerr << "[ERROR] Renderer init failed: " << err << "\n";
        return false;
    }

    // Dear ImGui init
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr; // Never drift panel layout across HiDPI scaling changes
    ImGui::StyleColorsDark();
    ImGui::GetStyle().WindowRounding = 5.0f;
    ImGui::GetStyle().FrameRounding = 3.0f;
    ImGui_ImplGlfw_InitForOpenGL(window_, false); // manually chain callbacks cleanly
    glfwSetKeyCallback(window_, ImGui_ImplGlfw_KeyCallback);
    glfwSetCharCallback(window_, ImGui_ImplGlfw_CharCallback);
    glfwSetCursorPosCallback(window_, ImGui_ImplGlfw_CursorPosCallback);
    ImGui_ImplOpenGL3_Init("#version 330");

    // Initialize Engineering Subsystems from Single Source of Geometry
    kin_.init(cfg_);
    phys_.init(cfg_);
    insp_.init(cfg_);
    ModelBuilder::buildRevisionDSimplified(cfg_, scene_);
    simCtrl_.init(cfg_, &kin_, &phys_, &logger_);
    ui_.init(scene_);

    for (const auto& g : scene_.groups()) opts_.groupVis[g] = true;
    opts_.opacityOverrides["S-P14"] = 0.34f;
    opts_.opacityOverrides["Measurement Tunnel"] = 1.0f;
    opts_.opacityOverrides["Supporting Frame"] = 1.0f;
    opts_.opacityOverrides["Sorting Bins"] = 0.88f;

    fruitUnitSphere_ = MeshFactory::createOblateSphere(1.0f, 1.0f, 1.0f, 20, 28);
    logger_.log(LogLevel::Info, 0.0f, "Loaded " + cfg_.geom.designRevision + " (" + std::to_string(scene_.nodes().size()) + " 3D CAD nodes).");
    return true;
}

void Application::handleViewportClick(float mx, float my) {
    int logW = winW_, logH = winH_;
    glfwGetWindowSize(window_, &logW, &logH);
    glm::vec3 orig, dir;
    cam_.screenToRay(mx, my, (float)logW, (float)logH, orig, dir);
    int curStep = opts_.assemblyMode && !scene_.assemblySteps().empty()
                ? scene_.assemblySteps()[opts_.assemblyStepIdx].step : 999;
    glm::vec3 hitPt;
    int id = scene_.pick(orig, dir, hitPt, opts_.groupVis, opts_.assemblyMode, curStep);
    if (id > 0) {
        if (insp_.measureModeActive) {
            insp_.setMeasurePoint(hitPt);
        } else {
            opts_.selectedNodeId = id;
        }
    }
}

void Application::renderOneFrame(float dt) {
    glfwGetFramebufferSize(window_, &winW_, &winH_);
    if (winW_ <= 0 || winH_ <= 0) return;

    // Assembly auto-play step progression
    if (opts_.assemblyMode && opts_.assemblyPlaying) {
        opts_.assemblyPlayTimer += dt;
        if (opts_.assemblyPlayTimer >= 1.5f) {
            opts_.assemblyPlayTimer = 0.0f;
            if (opts_.assemblyStepIdx + 1 < (int)scene_.assemblySteps().size()) opts_.assemblyStepIdx++;
            else opts_.assemblyPlaying = false;
        }
    }

    // Update Sorting Simulation & Kinematics
    simCtrl_.update(dt);

    // Update Hierarchical Scene Graph Transforms (Fixed servo bodies + Rotating shaft/horn/gate/chute!)
    int curAsmStep = opts_.assemblyMode && !scene_.assemblySteps().empty()
                   ? scene_.assemblySteps()[opts_.assemblyStepIdx].step : 999;
    scene_.updateTransforms(kin_.s1ShaftWorldTransform(), kin_.s2ShaftWorldTransform(),
                            opts_.explodeFactor, opts_.explodeScope,
                            opts_.assemblyMode, curAsmStep);

    // Gather DrawItems & Engineering Overlay Lines
    std::vector<DrawItem> drawItems;
    drawItems.reserve(scene_.nodes().size() + 16);
    overlayLines_.clear();
    clippedLines_.clear();
    dimLabels_.clear();

    scene_.gatherDrawItems(drawItems, overlayLines_, opts_.selectedNodeId, opts_.isolateSelected,
                           opts_.assemblyMode, curAsmStep, opts_.groupVis, opts_.opacityOverrides,
                           opts_.explodeFactor, opts_.explodeScope);

    // Add Active Dynamic Fruit + Settled Fruits inside Hollow Bins!
    auto appendFruit = [&](const FruitBody& f) {
        if (!f.active) return;
        float r = f.diameterMm * 0.5f;
        glm::mat4 fm = glm::translate(glm::mat4(1.0f), f.posMm())
                     * glm::mat4_cast(f.orient)
                     * glm::scale(glm::mat4(1.0f), glm::vec3(r, r, r * f.oblate));
        const char* mName = (f.trueCategory == 0) ? "orange_mentah"
                          : (f.trueCategory == 1 ? "orange_set" : "orange_matang");
        MaterialDef md = cfg_.getMaterial(mName);
        DrawItem di;
        di.mesh = fruitUnitSphere_.get();
        di.model = fm;
        di.color = md.color;
        di.alpha = 1.0f;
        di.shininess = md.shininess;
        di.spec = md.spec;
        di.highlightMode = (f.outcome == FruitOutcome::Jammed || f.outcome == FruitOutcome::DroppedOutside) ? 3 : 0;
        di.drawEdges = false;
        drawItems.push_back(di);
    };
    appendFruit(simCtrl_.activeFruit());
    for (const auto& sf : simCtrl_.settledFruits()) appendFruit(sf);

    // Engineering Overlays
    ModelBuilder::drawSensorVisualizations(cfg_, clippedLines_, opts_.showHCSR04Cone, opts_.showTCS34725FOV);
    kin_.drawKinematicOverlays(overlayLines_, opts_.showServoAxes, opts_.showSweptEnvelope);
    phys_.drawColliders(overlayLines_, kin_, opts_.showStaticColliders, opts_.showKinematicColliders, opts_.showContacts);
    if (opts_.showDimensions) insp_.drawDimensions(overlayLines_, dimLabels_);
    insp_.drawMeasureTool(overlayLines_);

    // Render 3D Viewport
    glm::mat4 view = cam_.viewMatrix();
    glm::mat4 proj = cam_.projMatrix((float)winW_ / (float)winH_);
    renderer_.beginFrame(winW_, winH_);
    renderer_.renderScene(view, proj, cam_.position(), drawItems, overlayLines_, clippedLines_,
                          opts_.renderMode, opts_.clip, opts_.showGrid, opts_.showAxes);

    // Render Dear ImGui Engineering Interface
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    ui_.render(cfg_, scene_, cam_, kin_, phys_, simCtrl_, insp_, logger_, opts_, fps_, view, proj, winW_, winH_, dimLabels_);
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    if (opts_.requestScreenshot) {
        opts_.requestScreenshot = false;
        std::string shotPath = projectRoot_ + "/screenshot_capture.png";
        if (renderer_.saveFramebufferPNG(shotPath, winW_, winH_)) {
            logger_.log(LogLevel::Info, simCtrl_.simTimeSec(), "Saved PNG screenshot -> " + shotPath);
        }
    }
    glfwSwapBuffers(window_);
}

int Application::runInteractive() {
    double prevTime = glfwGetTime();
    while (!glfwWindowShouldClose(window_)) {
        glfwPollEvents();
        double now = glfwGetTime();
        float dt = static_cast<float>(now - prevTime);
        prevTime = now;
        if (dt > 0.0001f) fps_ = 0.9f * fps_ + 0.1f * (1.0f / dt);

        if (glfwGetKey(window_, GLFW_KEY_ESCAPE) == GLFW_PRESS) glfwSetWindowShouldClose(window_, GLFW_TRUE);
        if (glfwGetKey(window_, GLFW_KEY_F12) == GLFW_PRESS) opts_.requestScreenshot = true;

        // Collect camera input (respecting ImGui capture)
        InputState in;
        double mx, my;
        glfwGetCursorPos(window_, &mx, &my);
        if (firstMouse_) { lastMouseX_ = mx; lastMouseY_ = my; firstMouse_ = false; }
        in.mouseDx = static_cast<float>(mx - lastMouseX_);
        in.mouseDy = static_cast<float>(my - lastMouseY_);
        lastMouseX_ = mx; lastMouseY_ = my;

        if (!ImGui::GetIO().WantCaptureKeyboard) {
            in.forward  = glfwGetKey(window_, GLFW_KEY_W) == GLFW_PRESS;
            in.backward = glfwGetKey(window_, GLFW_KEY_S) == GLFW_PRESS;
            in.left     = glfwGetKey(window_, GLFW_KEY_A) == GLFW_PRESS;
            in.right    = glfwGetKey(window_, GLFW_KEY_D) == GLFW_PRESS;
            in.down     = glfwGetKey(window_, GLFW_KEY_Q) == GLFW_PRESS;
            in.up       = glfwGetKey(window_, GLFW_KEY_E) == GLFW_PRESS;
            in.fast     = glfwGetKey(window_, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS || glfwGetKey(window_, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
            in.slow     = glfwGetKey(window_, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS || glfwGetKey(window_, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS;

            // Multi-class 1-click keyboard shortcuts (edge-triggered, NEVER drops clicks while busy!)
            const int hotKeys[5] = {GLFW_KEY_1, GLFW_KEY_2, GLFW_KEY_3, GLFW_KEY_4, GLFW_KEY_9};
            for (int k = 0; k < 5; ++k) {
                bool down = (glfwGetKey(window_, hotKeys[k]) == GLFW_PRESS);
                if (down && !prevHotkeys_[k]) {
                    if (k == 0) simCtrl_.enqueueCategoryWithCurrentSize(0);       // 1: Mentah (W1)
                    else if (k == 1) simCtrl_.enqueueCategoryWithCurrentSize(1);  // 2: Setengah Matang (W2)
                    else if (k == 2) simCtrl_.enqueueCategoryWithCurrentSize(2);  // 3: Matang (W3)
                    else if (k == 3) simCtrl_.enqueue3Mix();                      // 4: 3-Mix (1 each)
                    else if (k == 4) simCtrl_.enqueue9FullCombinations();         // 9: Full 3x3 Matrix
                }
                prevHotkeys_[k] = down;
            }
        }
        if (!ImGui::GetIO().WantCaptureMouse) {
            in.lmbDown = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
            in.mmbDown = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
            in.rmbDown = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
            in.scrollY = pendingScrollY_;
        }
        pendingScrollY_ = 0.0f;

        cam_.update(std::min(dt, 0.05f), in, phys_.staticCollidersMm());
        renderOneFrame(dt);
    }
    return 0;
}

int Application::runCaptureShots(const std::string& outDir) {
    std::filesystem::create_directories(outDir);
    auto snap = [&](const std::string& fname, int warmupFrames = 3) {
        for (int i = 0; i < warmupFrames; ++i) {
            glfwPollEvents();
            renderOneFrame(1.0f / 60.0f);
        }
        std::string path = outDir + "/" + fname;
        bool ok = renderer_.saveFramebufferPNG(path, winW_, winH_);
        std::cout << (ok ? "[SHOT OK] " : "[SHOT FAIL] ") << path << "\n";
    };

    // Shot 1: Complete EC-01 3D CAD Isometric + Default Sorting Sim Panel + 1-Click Multi-Class Top Bar + Dimensions
    opts_.showUI = true;
    opts_.activeRightTab = 2; // Sorting Sim default tab!
    opts_.showDimensions = true;
    opts_.showHCSR04Cone = true;
    opts_.showTCS34725FOV = true;
    opts_.showFruitLabel = true;
    cam_.applyPreset(CameraPreset::Isometric);
    snap("01_isometric_cad_ui.png");

    // Seed one Setengah Matang (Ø74 mm) orange rolled cleanly against CLOSED S1 + S-P09B rounded stopper pins!
    opts_.showDimensions = false;
    simCtrl_.resetAll();
    simCtrl_.mode = SimMode::Physics;
    simCtrl_.playing = true;
    QueuedFruit sampleQf;
    sampleQf.category = 1; // Setengah Matang (vivid yellow-orange!)
    sampleQf.diameterMm = 74.0f;
    sampleQf.massG = 195.0f;
    sampleQf.oblate = 0.96f;
    simCtrl_.enqueueExactFruit(sampleQf);
    for (int k = 0; k < 68; ++k) simCtrl_.update(1.0f / 60.0f); // stabilizes in measurement chamber!
    simCtrl_.playing = false; // pause cleanly for close-up inspections

    // Shot 2: EC-01 Elevated Upper-Right Side HC-SR04 Close-Up (+35° from top, +67.7 mm outside PVC OD, beam cone hitting seated orange!)
    cam_.applyPreset(CameraPreset::HCSR04SideSensor);
    snap("02_ec01_side_hcsr04_closeup.png");

    // Shot 3: S1 Gate + S-P09B Rounded Dual-Pin Stopper Close-Up (with live synced capsule colliders & floating 3D fruit label!)
    opts_.showKinematicColliders = true;
    opts_.showContacts = true;
    cam_.applyPreset(CameraPreset::S1GateAndStopper);
    snap("03_s1_gate_stopper_closeup.png");
    opts_.showKinematicColliders = false;
    opts_.showContacts = false;

    // Shot 4: Hollow PVC Tunnel Cutaway (Cross-Section X = 189 mm, keeping X >= 189 so elevated right HC-SR04, cutout, orange & S-P09B pin are all visible!)
    opts_.clip.enableX = true; opts_.clip.flipX = true; opts_.clip.valX = 189.0f;
    cam_.applyPreset(CameraPreset::TunnelInterior);
    snap("04_tunnel_interior_cutaway.png");
    opts_.clip.enableX = false;
    opts_.clip.flipX = false;

    // Shot 5: S1 (+90° Outward Blade + Golden Rounded Pins!) & S2 (-35°) Kinematics with Swept Envelopes & Synced Colliders
    simCtrl_.resetAll();
    simCtrl_.playing = false;
    kin_.setImmediate(90.0f, -35.0f);
    opts_.showServoAxes = true;
    opts_.showSweptEnvelope = true;
    opts_.showKinematicColliders = true;
    opts_.activeRightTab = 0; // Show Mech & Explode telemetry alongside kinematics!
    cam_.applyPreset(CameraPreset::ServoS1CloseUp);
    snap("05_s1_s2_kinematics_swept.png");
    opts_.showServoAxes = false;
    opts_.showSweptEnvelope = false;
    opts_.showKinematicColliders = false;
    opts_.activeRightTab = 2;

    // Shot 6: Full Exploded View (65%) showing EC-01 Side HC-SR04 Cantilever Tower & S-P09B Rounded Pins
    kin_.setImmediate(0.0f, 0.0f);
    opts_.explodeFactor = 0.65f;
    opts_.explodeScope = "Complete Assembly";
    cam_.focusPoint({235.0f, 240.0f, 175.0f}, 960.0f);
    snap("06_exploded_view_65pct.png");
    opts_.explodeFactor = 0.0f;

    // Shot 7: Interactive Assembly Mode (Step 16 — S1 Gate Blade + S-P09B Rounded Dual-Pin Stopper)
    opts_.assemblyMode = true;
    opts_.assemblyStepIdx = 14; // Step 16 S1 Boom + S-P09B Stopper!
    opts_.activeRightTab = 1;   // Show Assembly Step 16 instructions panel!
    cam_.applyPreset(CameraPreset::Isometric);
    snap("07_assembly_mode_step16.png");
    opts_.assemblyMode = false;

    // Shot 8: Live Multi-Class Physics Simulation — ALL 9 Full Combinations (3 Maturities x 3 Sizes [55/70/85 mm]) Physically Seated in Hollow Bins W1/W2/W3!
    simCtrl_.resetAll();
    simCtrl_.mode = SimMode::Physics;
    simCtrl_.playing = true;
    simCtrl_.playbackSpeed = 1.0f;
    simCtrl_.enqueue9FullCombinations();
    for (int k = 0; k < 4200; ++k) {
        simCtrl_.update(1.0f / 60.0f);
        if (simCtrl_.queueSize() == 0 && simCtrl_.state() == SimState::IDLE) break;
    }
    opts_.activeRightTab = 3; // Show Virtual OLED & Live Dashboard counters (W1:03 W2:03 W3:03!)
    cam_.applyPreset(CameraPreset::SortingBins);
    snap("08_physics_9full_combos_bins.png");

    // Shot 9: Diagnostics Panel — Separated Synthetic Classification 3x3 Matrix, Mechanical Routing 3x3 Matrix, End-to-End Accuracy & EC-01 Clearance Audit!
    opts_.activeRightTab = 4; // Diagnostics tab
    cam_.applyPreset(CameraPreset::Isometric);
    snap("09_diagnostics_confusion_matrices.png");

    return 0;
}

void Application::shutdown() {
    if (window_) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
    glfwTerminate();
}

} // namespace sim
