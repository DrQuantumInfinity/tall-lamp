/*
 *
 *    Copyright (c) 2021-2023 Project CHIP Authors
 *
 *    Licensed under the Apache License, Version 2.0 (the "License");
 *    you may not use this file except in compliance with the License.
 *    You may obtain a copy of the License at
 *
 *        http://www.apache.org/licenses/LICENSE-2.0
 *
 *    Unless required by applicable law or agreed to in writing, software
 *    distributed under the License is distributed on an "AS IS" BASIS,
 *    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *    See the License for the specific language governing permissions and
 *    limitations under the License.
 */

#pragma once

#include "esp_log.h"
#include <math.h>
#include <vector>

float color_lerp(float from, float to, float t);
float invLerp(float from, float to, float value, bool clamp = true);
float color_remap(float origFrom, float origTo, float targetFrom, float targetTo, float value);
std::vector<float> multiLerp(std::vector<float> boundaries, float target);