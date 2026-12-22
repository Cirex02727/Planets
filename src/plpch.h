#pragma once

// Librerie Standard
#include <iostream>
#include <memory>
#include <vector>
#include <string>
#include <array>
#include <cstdint>
#include <algorithm>
#include <filesystem>
#include <functional>

// OpenGL & Windowing (GLAD sempre prima di GLFW)
#include <glad/glad.h>
#include <GLFW/glfw3.h>

// Matematica (GLM)
#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

// ImGui
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

// Spdlog
#include "core/log.h" 
