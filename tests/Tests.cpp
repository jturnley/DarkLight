// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.
// Offline tests: bodies as other plugins add them, and the shader on Direct3D's software renderer.
//   DarkLightTests [folder]
// With a folder of shaders compiled from the Open Shaders feature this came from (flat.cso, flat_reverse.cso, vr.cso, vr_reverse.cso), its
// picture is compared with theirs too.
#include "BodyData.h"
#include "CameraData.h"
#include "FrameData.h"

#include <DirectXMath.h>
#include <DirectXPackedVector.h>
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "shaders/DarkLightCS.h"
#include "shaders/MeterCS.h"
#include "shaders/DarkLightCS_VR.h"

using namespace DirectX;
using Microsoft::WRL::ComPtr;

namespace
{
	int failures = 0;

	void Check(bool a_passed, const std::string& a_what)
	{
		std::printf("%s %s\n", a_passed ? "ok  " : "FAIL", a_what.c_str());
		failures += !a_passed;
	}

	constexpr UINT  kWidth = 384;
	constexpr UINT  kHeight = 216;
	constexpr float kNear = 15.0f;
	constexpr float kFar = 100000.0f;

	struct Vector
	{
		float x, y, z;
		Vector operator+(const Vector& o) const { return { x + o.x, y + o.y, z + o.z }; }
		Vector operator-(const Vector& o) const { return { x - o.x, y - o.y, z - o.z }; }
		Vector operator*(float s) const { return { x * s, y * s, z * s }; }
		float  Dot(const Vector& o) const { return x * o.x + y * o.y + z * o.z; }
		Vector Unit() const { return *this * (1.0f / std::sqrt(Dot(*this))); }
	};

	const Vector kCamera{ 12000.0f, -34000.0f, 5120.0f };
	const Vector kRight = Vector{ 0.8f, -0.6f, 0.0f };
	const Vector kForward = Vector{ 0.6f, 0.8f, -0.15f }.Unit();
	const Vector kUp = Vector{ kRight.y * kForward.z - kRight.z * kForward.y, kRight.z * kForward.x - kRight.x * kForward.z, kRight.x * kForward.y - kRight.y * kForward.x };

	struct Hit
	{
		float  viewDepth = 0.0f;  // 0 for the sky
		Vector normal{};
	};

	// A floor 120 units under the camera, with a pillar on it that casts a bright shadow.
	Hit Trace(const Vector& a_origin, const Vector& a_direction)
	{
		Hit        best;
		float      nearest = 5000.0f;
		const auto accept = [&](float a_distance, const Vector& a_normal) {
			if (a_distance > 1.0f && a_distance < nearest) {
				nearest = a_distance;
				best = { a_distance * a_direction.Dot(kForward), a_normal };
			}
		};
		accept((kCamera.z - 120.0f - a_origin.z) / a_direction.z, { 0.0f, 0.0f, 1.0f });
		const Vector axis = kCamera + Vector{ kForward.x, kForward.y, 0.0f }.Unit() * 380.0f + kRight * 60.0f;
		const float  dx = a_origin.x - axis.x, dy = a_origin.y - axis.y;
		const float  a = a_direction.x * a_direction.x + a_direction.y * a_direction.y;
		const float  b = dx * a_direction.x + dy * a_direction.y;
		const float  c = dx * dx + dy * dy - 25.0f * 25.0f;
		if (const float root = b * b - a * c; root > 0.0f) {
			const float  distance = (-b - std::sqrt(root)) / a;
			const Vector point = a_origin + a_direction * distance;
			if (point.z < kCamera.z + 10.0f)
				accept(distance, Vector{ point.x - axis.x, point.y - axis.y, 0.0f }.Unit());
		}
		return best;
	}

	struct Variant
	{
		const char* name;
		bool        vr;
		bool        reverse;
	};

	struct Scene
	{
		std::vector<float>         depth = std::vector<float>(kWidth * kHeight);
		std::vector<std::uint32_t> normals = std::vector<std::uint32_t>(kWidth * kHeight);
		std::vector<XMFLOAT4>      gameConstants;
		std::vector<XMFLOAT4>      sharedConstants = std::vector<XMFLOAT4>(4096);
	};

	constexpr float kScaleX = 0.75f;
	constexpr float kScaleY = 0.75f;

	Scene MakeScene(const Variant& a_variant)
	{
		Scene       scene;
		const UINT  eyes = a_variant.vr ? 2 : 1;
		const float scaleY = 1.0f / std::tan(0.6f);
		const float scaleX = scaleY * kHeight / (kWidth / static_cast<float>(eyes));

		XMMATRIX proj(scaleX, 0, 0, 0, 0, scaleY, 0, 0, 0, 0, kFar / (kFar - kNear), -kFar * kNear / (kFar - kNear), 0, 0, 1, 0);
		if (a_variant.reverse)
			proj.r[2] = XMVectorSubtract(proj.r[3], proj.r[2]);
		const XMMATRIX view(kRight.x, kRight.y, kRight.z, 0, kUp.x, kUp.y, kUp.z, 0, kForward.x, kForward.y, kForward.z, 0, 0, 0, 0, 1);
		// Rows as the shader reads them, for column vectors.
		const XMMATRIX viewProj = XMMatrixMultiply(proj, view);
		const auto     push = [&](const XMMATRIX& a_matrix) {
			for (UINT eye = 0; eye < eyes; ++eye) {
				XMFLOAT4X4 rows;
				XMStoreFloat4x4(&rows, a_matrix);
				for (int row = 0; row < 4; ++row)
					scene.gameConstants.emplace_back(rows.m[row][0], rows.m[row][1], rows.m[row][2], rows.m[row][3]);
			}
		};
		push(view);
		push(proj);
		push(viewProj);
		push(viewProj);
		push(viewProj);
		push(proj);
		push(XMMatrixInverse(nullptr, proj));
		push(XMMatrixInverse(nullptr, view));
		push(XMMatrixInverse(nullptr, viewProj));
		push(XMMatrixInverse(nullptr, proj));
		std::array<Vector, 2> origins{ kCamera - kRight * 2.5f, kCamera + kRight * 2.5f };
		if (!a_variant.vr)
			origins[0] = kCamera;
		for (int pass = 0; pass < 2; ++pass) {
			for (UINT eye = 0; eye < eyes; ++eye)
				scene.gameConstants.emplace_back(origins[eye].x, origins[eye].y, origins[eye].z, 0.0f);
		}
		scene.gameConstants.emplace_back(1.0f, 0.0f, 0.0f, 0.0f);
		scene.gameConstants.emplace_back(kScaleX, kScaleY, kScaleX, kScaleY);
		scene.gameConstants.emplace_back(1.0f / kScaleX, 1.0f / kScaleY, kScaleX, kScaleX);
		scene.sharedConstants[33] = { kFar, kNear, kFar - kNear, kFar * kNear };
		scene.sharedConstants[34] = { static_cast<float>(kWidth), static_cast<float>(kHeight), 1.0f / kWidth, 1.0f / kHeight };

		for (UINT y = 0; y < kHeight; ++y) {
			for (UINT x = 0; x < kWidth; ++x) {
				float      u = (static_cast<float>(x) + 0.5f) / (kWidth * kScaleX);
				const auto v = (static_cast<float>(y) + 0.5f) / (kHeight * kScaleY);
				const UINT eye = a_variant.vr && u >= 0.5f ? 1 : 0;
				if (a_variant.vr)
					u = u * 2.0f - static_cast<float>(eye);
				const Vector ray = (kForward + kRight * ((2.0f * u - 1.0f) / scaleX) + kUp * ((1.0f - 2.0f * v) / scaleY)).Unit();
				const auto   hit = Trace(origins[eye], ray);
				float        depth = hit.viewDepth > 0.0f ? kFar / (kFar - kNear) * (1.0f - kNear / hit.viewDepth) : 1.0f;
				if (a_variant.reverse)
					depth = hit.viewDepth > 0.0f ? kNear / (kFar - kNear) * (kFar / hit.viewDepth - 1.0f) : 0.0f;
				scene.depth[y * kWidth + x] = depth;

				// The inverse of the shader's octahedral decoding, which negates.
				const Vector normal{ -hit.normal.Dot(kRight), -hit.normal.Dot(kUp), -hit.normal.Dot(kForward) };
				const float  length = std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z);
				float        nx = 0.0f, ny = 0.0f;
				if (length > 0.0f) {
					nx = normal.x / length;
					ny = normal.y / length;
					if (normal.z < 0.0f) {
						const float foldedX = (1.0f - std::abs(ny)) * (nx >= 0.0f ? 1.0f : -1.0f);
						ny = (1.0f - std::abs(nx)) * (ny >= 0.0f ? 1.0f : -1.0f);
						nx = foldedX;
					}
				}
				const auto pack = [](float a_value) { return static_cast<std::uint32_t>(std::lround(std::clamp(a_value * 0.5f + 0.5f, 0.0f, 1.0f) * 1023.0f)); };
				constexpr std::uint32_t kGloss = 614;  // 0.6
				scene.normals[y * kWidth + x] = pack(nx) | pack(ny) << 10 | kGloss << 20;
			}
		}
		return scene;
	}

	DarkLight::Float3 ToFloat3(const Vector& a_vector)
	{
		return { a_vector.x, a_vector.y, a_vector.z };
	}

	constexpr float                kReach = 300.0f;
	constexpr float                kStrength = 1.5f;
	constexpr float                kSmokeReach = 40.0f;
	constexpr float                kSmokeDensity = 0.12f;
	constexpr std::array<float, 3> kGlowColor{ 2.1f, 4.2f, 6.0f };

	DarkLight::FrameData MakeFrame(bool a_hasNormals)
	{
		DarkLight::FrameData frame{};
		const Vector         ahead = Vector{ kForward.x, kForward.y, 0.0f }.Unit();
		frame.lights[0] = { ToFloat3(kCamera + ahead * 500.0f - kRight * 250.0f - Vector{ 0, 0, 60 }), 300.0f, { 3.0f, 2.0f, 1.0f }, 16.0f };
		frame.lightCount = 1;
		frame.haze = 0.35f;
		frame.directional = 0.5f;
		frame.glint = 1.0f;
		frame.shadowSteps = 12;
		frame.frameIndex = 5;
		frame.absorptionScale = 1.0f / 1.6f;
		frame.time = 123.4f;
		for (int i = 0; i < 3; ++i) {
			const Vector                feet = kCamera + ahead * (320.0f + 180.0f * static_cast<float>(i)) + kRight * (150.0f * static_cast<float>(i) - 100.0f) - Vector{ 0, 0, 120 };
			const auto                  capsule = [](const Vector& a_start, float a_radius, const Vector& a_end) { return DarkLightAPI::Capsule{ { a_start.x, a_start.y, a_start.z }, a_radius, { a_end.x, a_end.y, a_end.z }, 0.0f }; };
			const DarkLightAPI::Capsule capsules[]{
				capsule(feet + Vector{ 0, 0, 20 }, 10.0f, feet + Vector{ 0, 0, 100 }),
				capsule(feet + Vector{ 0, 0, 80 } - kRight * 25.0f, 4.0f, feet + Vector{ 0, 0, 80 } + kRight * 25.0f)
			};
			DarkLightAPI::Body body{};
			body.capsules = capsules;
			body.capsuleCount = 2;
			body.solid = i == 1;
			body.reach = kReach;
			body.strength = kStrength * (1.0f + static_cast<float>(i));
			body.air = i == 2 ? 0.5f : 1.0f;
			body.smokeReach = kSmokeReach;
			body.smokeDensity = kSmokeDensity;
			std::ranges::copy(kGlowColor, body.glowColor);
			body.glowRadius = 0.8f;
			body.glowHalo = 0.02f;
			for (int side = 0; side < 2; ++side) {
				const Vector position = feet + Vector{ 0, 0, 105 } + kRight * (side ? 2.6f : -2.6f) - ahead * 11.0f;
				body.glows[side] = { { position.x, position.y, position.z }, 1.0f };
			}
			DarkLight::AddBody(frame, body);
		}
		frame.bufferSize[0] = kWidth;
		frame.bufferSize[1] = kHeight;
		frame.hasNormals = a_hasNormals;
		return frame;
	}

	// The same scene as the original shader reads it: one reach, smoke and color for all, scaled for each body.
	struct OriginalBody
	{
		DarkLight::Float3 center;
		float             boundRadius;
		DarkLight::Float4 eyes[2];
		float             eyeRadius;
		std::uint32_t     firstCapsule;
		std::uint32_t     capsuleCount;
		std::uint32_t     blackBody;
		float             reachScale;
		float             smokeRadius;
		float             strengthScale;
		float             eyeHalo;
		float             airDarkness;
		float             pad[3];
	};

	struct OriginalFrame
	{
		DarkLight::LightData lights[DarkLight::kMaxLights];
		std::uint32_t        lightCount;
		float                haze, directional, glint;
		std::uint32_t        shadowSteps, frameIndex, bodyCount;
		float                absorptionScale, reach, strength, smokeReach, smokeDensity;
		float                eyeColor[3];
		float                time;
		OriginalBody         bodies[DarkLight::kMaxBodies];
		DarkLight::Capsule   capsules[DarkLight::kMaxCapsules];
	};
	static_assert(sizeof(OriginalBody) == 96 && sizeof(OriginalFrame) == 512 + 64 + 768 + 3072);

	OriginalFrame ToOriginal(const DarkLight::FrameData& a_frame)
	{
		OriginalFrame result{};
		std::ranges::copy(a_frame.lights, result.lights);
		std::ranges::copy(a_frame.capsules, result.capsules);
		std::ranges::copy(kGlowColor, result.eyeColor);
		result.lightCount = a_frame.lightCount;
		result.haze = a_frame.haze;
		result.directional = a_frame.directional;
		result.glint = a_frame.glint;
		result.shadowSteps = a_frame.shadowSteps;
		result.frameIndex = a_frame.frameIndex;
		result.bodyCount = a_frame.bodyCount;
		result.absorptionScale = a_frame.absorptionScale;
		result.reach = kReach;
		result.strength = kStrength;
		result.smokeReach = kSmokeReach;
		result.smokeDensity = kSmokeDensity;
		result.time = a_frame.time;
		for (std::uint32_t i = 0; i < a_frame.bodyCount; ++i) {
			const auto& body = a_frame.bodies[i];
			result.bodies[i] = { body.center, body.boundRadius, { body.glows[0], body.glows[1] }, body.glowRadius, body.firstCapsule, body.capsuleCount, body.solid,
				body.reach / kReach, body.smokeRadius, body.strength / kStrength, body.glowHalo, body.air, {} };
		}
		return result;
	}

	void TestBodies()
	{
		auto frame = std::make_unique<DarkLight::FrameData>();
		const DarkLightAPI::Capsule capsules[]{ { { 0, 0, 0 }, 2, { 0, 0, 10 }, 0 }, { { -5, 0, 5 }, 1, { 5, 0, 5 }, 0 } };
		DarkLightAPI::Body          body{};
		body.capsules = capsules;
		body.capsuleCount = 2;
		body.reach = 100.0f;
		body.smokeReach = 10.0f;
		body.strength = 1.0f;
		body.air = 3.0f;
		Check(DarkLight::AddBody(*frame, body) && frame->bodyCount == 1, "a body is added");
		const auto& data = frame->bodies[0];
		const float radius = std::hypot(6.0f, 2.0f, 7.0f);
		Check(data.center.x == 0.0f && data.center.z == 5.0f && std::abs(data.boundRadius - radius - 100.0f) < 1e-3f && std::abs(data.smokeRadius - radius - 10.0f) < 1e-3f, "its bounds hold every capsule");
		Check(data.air == 1.0f, "darkness in the air is at most full");

		auto bad = body;
		bad.strength = std::numeric_limits<float>::quiet_NaN();
		Check(!DarkLight::AddBody(*frame, bad), "a value that is not a number is refused");
		bad = body;
		bad.capsuleCount = DarkLightAPI::kMaxCapsulesPerBody + 1;
		Check(!DarkLight::AddBody(*frame, bad), "too many capsules are refused");
		bad = body;
		bad.capsuleCount = 0;
		Check(!DarkLight::AddBody(*frame, bad) && frame->bodyCount == 1, "a body without a shape is refused and leaves no trace");
		while (frame->bodyCount < DarkLightAPI::kMaxBodies)
			DarkLight::AddBody(*frame, body);
		Check(!DarkLight::AddBody(*frame, body), "a full frame takes no more");
	}

	class Gpu
	{
	public:
		Gpu()
		{
			constexpr auto kLevel = D3D_FEATURE_LEVEL_11_1;
			ready = SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &kLevel, 1, D3D11_SDK_VERSION, &device, nullptr, &context));
		}

		std::vector<XMFLOAT4> Run(const void* a_code, std::size_t a_size, const Scene& a_scene, const auto& a_frame)
		{
			ComPtr<ID3D11ComputeShader> shader;
			if (FAILED(device->CreateComputeShader(a_code, a_size, nullptr, &shader)))
				return {};
			std::vector<PackedVector::XMHALF4> color(kWidth * kHeight, PackedVector::XMHALF4(0.8f, 0.5f, 0.3f, 0.25f));
			const auto output = MakeTexture(DXGI_FORMAT_R16G16B16A16_FLOAT, color.data(), sizeof(color[0]), D3D11_BIND_UNORDERED_ACCESS);
			const auto absorbed = MakeTexture(DXGI_FORMAT_R16_FLOAT, color.data(), 2, D3D11_BIND_UNORDERED_ACCESS);
			const auto depth = MakeTexture(DXGI_FORMAT_R32_FLOAT, a_scene.depth.data(), 4, D3D11_BIND_SHADER_RESOURCE);
			const auto normals = MakeTexture(DXGI_FORMAT_R10G10B10A2_UNORM, a_scene.normals.data(), 4, D3D11_BIND_SHADER_RESOURCE);
			std::array<ComPtr<ID3D11UnorderedAccessView>, 2> outputs;
			std::array<ComPtr<ID3D11ShaderResourceView>, 2>  views;
			device->CreateUnorderedAccessView(output.Get(), nullptr, &outputs[0]);
			device->CreateUnorderedAccessView(absorbed.Get(), nullptr, &outputs[1]);
			device->CreateShaderResourceView(depth.Get(), nullptr, &views[0]);
			device->CreateShaderResourceView(normals.Get(), nullptr, &views[1]);
			const auto frame = MakeBuffer(&a_frame, sizeof(a_frame));
			const auto shared = MakeBuffer(a_scene.sharedConstants.data(), a_scene.sharedConstants.size() * sizeof(XMFLOAT4));
			const auto game = MakeBuffer(a_scene.gameConstants.data(), a_scene.gameConstants.size() * sizeof(XMFLOAT4));

			ID3D11UnorderedAccessView* const rawOutputs[]{ outputs[0].Get(), outputs[1].Get() };
			ID3D11ShaderResourceView* const  rawViews[]{ views[0].Get(), views[1].Get() };
			context->ClearState();
			context->CSSetShader(shader.Get(), nullptr, 0);
			context->CSSetConstantBuffers(0, 1, frame.GetAddressOf());
			context->CSSetConstantBuffers(5, 1, shared.GetAddressOf());
			context->CSSetConstantBuffers(12, 1, game.GetAddressOf());
			context->CSSetShaderResources(0, 2, rawViews);
			context->CSSetUnorderedAccessViews(0, 2, rawOutputs, nullptr);
			context->Dispatch((kWidth + 7) / 8, (kHeight + 7) / 8, 1);
			context->ClearState();

			D3D11_TEXTURE2D_DESC desc{};
			output->GetDesc(&desc);
			desc.Usage = D3D11_USAGE_STAGING;
			desc.BindFlags = 0;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			ComPtr<ID3D11Texture2D> staging;
			device->CreateTexture2D(&desc, nullptr, &staging);
			context->CopyResource(staging.Get(), output.Get());
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return {};
			std::vector<XMFLOAT4> result(kWidth * kHeight);
			for (UINT y = 0; y < kHeight; ++y) {
				const auto* row = reinterpret_cast<const PackedVector::XMHALF4*>(static_cast<const std::byte*>(mapped.pData) + y * mapped.RowPitch);
				for (UINT x = 0; x < kWidth; ++x)
					XMStoreFloat4(&result[y * kWidth + x], PackedVector::XMLoadHalf4(row + x));
			}
			context->Unmap(staging.Get(), 0);
			return result;
		}

		/** @brief The metering copy, half the size, of a scene of one color with a darkness texture whose used part is a quarter. */
		std::vector<XMFLOAT4> RunMeter(const XMFLOAT4& a_color, float a_darkness)
		{
			ComPtr<ID3D11ComputeShader> shader;
			if (FAILED(device->CreateComputeShader(g_MeterCS, sizeof(g_MeterCS), nullptr, &shader)))
				return {};
			const std::vector<XMFLOAT4> color(kWidth * kHeight, a_color);
			std::vector<float>          absorbed(kWidth * kHeight, 4.9f);  // Outside the used part: must not be read
			for (UINT y = 0; y < kHeight / 2; ++y)
				std::fill_n(absorbed.begin() + y * kWidth, kWidth / 2, a_darkness);
			const auto                       scene = MakeTexture(DXGI_FORMAT_R32G32B32A32_FLOAT, color.data(), sizeof(color[0]), D3D11_BIND_SHADER_RESOURCE);
			const auto                       darkness = MakeTexture(DXGI_FORMAT_R32_FLOAT, absorbed.data(), 4, D3D11_BIND_SHADER_RESOURCE);
			ComPtr<ID3D11Texture2D>          output, staging;
			ComPtr<ID3D11UnorderedAccessView> outputView;
			D3D11_TEXTURE2D_DESC             desc{ kWidth / 2, kHeight / 2, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0 };
			device->CreateTexture2D(&desc, nullptr, &output);
			device->CreateUnorderedAccessView(output.Get(), nullptr, &outputView);
			std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
			device->CreateShaderResourceView(scene.Get(), nullptr, &views[0]);
			device->CreateShaderResourceView(darkness.Get(), nullptr, &views[1]);
			ID3D11ShaderResourceView* const rawViews[]{ views[0].Get(), views[1].Get() };
			constexpr std::array<float, 4>  kUsed{ 0.5f, 0.5f, 0.0f, 0.0f };
			const auto                      constants = MakeBuffer(kUsed.data(), sizeof(kUsed));
			context->ClearState();
			context->CSSetShader(shader.Get(), nullptr, 0);
			context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
			context->CSSetShaderResources(0, 2, rawViews);
			context->CSSetUnorderedAccessViews(0, 1, outputView.GetAddressOf(), nullptr);
			context->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);
			context->ClearState();
			desc.Usage = D3D11_USAGE_STAGING;
			desc.BindFlags = 0;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			device->CreateTexture2D(&desc, nullptr, &staging);
			context->CopyResource(staging.Get(), output.Get());
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return {};
			std::vector<XMFLOAT4> result;
			for (UINT y = 0; y < desc.Height; ++y) {
				const auto* row = reinterpret_cast<const XMFLOAT4*>(static_cast<const std::byte*>(mapped.pData) + y * mapped.RowPitch);
				result.insert(result.end(), row, row + desc.Width);
			}
			context->Unmap(staging.Get(), 0);
			return result;
		}

		bool ready = false;

	private:
		ComPtr<ID3D11Texture2D> MakeTexture(DXGI_FORMAT a_format, const void* a_data, UINT a_texelSize, UINT a_bind)
		{
			const D3D11_TEXTURE2D_DESC   desc{ kWidth, kHeight, 1, 1, a_format, { 1, 0 }, D3D11_USAGE_DEFAULT, a_bind, 0, 0 };
			const D3D11_SUBRESOURCE_DATA data{ a_data, kWidth * a_texelSize, 0 };
			ComPtr<ID3D11Texture2D>      texture;
			device->CreateTexture2D(&desc, &data, &texture);
			return texture;
		}

		ComPtr<ID3D11Buffer> MakeBuffer(const void* a_data, std::size_t a_size)
		{
			const D3D11_BUFFER_DESC      desc{ static_cast<UINT>(a_size), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
			const D3D11_SUBRESOURCE_DATA data{ a_data, 0, 0 };
			ComPtr<ID3D11Buffer>         buffer;
			device->CreateBuffer(&desc, &data, &buffer);
			return buffer;
		}

		ComPtr<ID3D11Device>        device;
		ComPtr<ID3D11DeviceContext> context;
	};

	struct Difference
	{
		double mean = 0.0;
		double largest = 0.0;
		double offShare = 0.0;  // Pixels that differ visibly
	};

	Difference Compare(const std::vector<XMFLOAT4>& a_left, const std::vector<XMFLOAT4>& a_right)
	{
		constexpr double kVisible = 0.004;
		Difference       result;
		for (std::size_t i = 0; i < a_left.size(); ++i) {
			const double off = std::max({ std::abs(a_left[i].x - a_right[i].x), std::abs(a_left[i].y - a_right[i].y), std::abs(a_left[i].z - a_right[i].z), std::abs(a_left[i].w - a_right[i].w) });
			result.mean += off;
			result.largest = std::max(result.largest, std::isfinite(off) ? off : 1e9);
			result.offShare += off <= kVisible ? 0.0 : 1.0;
		}
		result.mean /= static_cast<double>(a_left.size());
		result.offShare /= static_cast<double>(a_left.size());
		return result;
	}

	void SaveImage(const std::filesystem::path& a_path, const std::vector<XMFLOAT4>& a_image)
	{
		std::ofstream file(a_path, std::ios::binary);
		file << "P6\n" << kWidth << ' ' << kHeight << "\n255\n";
		for (const auto& pixel : a_image) {
			for (const float value : { pixel.x, pixel.y, pixel.z })
				file.put(static_cast<char>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)));
		}
	}

	// The camera table holds the same matrices for row vectors. Everything the shader reads must come out as the game's own constants do.
	void TestCamera()
	{
		for (const Variant& variant : { Variant{ "flat", false, false }, Variant{ "vr_reverse", true, true } }) {
			const std::size_t          eyes = variant.vr ? 2 : 1;
			const auto                 expected = MakeScene(variant).gameConstants;
			DarkLight::CameraConstants constants;
			const auto                 matrix = [&](std::size_t a_place, std::size_t a_eye) {
				XMMATRIX rows;
				for (std::size_t row = 0; row < 4; ++row)
					rows.r[row] = XMLoadFloat4(&expected[(a_place * eyes + a_eye) * 4 + row]);
				return XMMatrixTranspose(rows);
			};
			for (std::size_t eye = 0; eye < eyes; ++eye) {
				const auto& position = expected[40 * eyes + eye];
				DarkLight::SetEye(constants, eyes, eye, matrix(0, eye), matrix(1, eye), matrix(2, eye), { position.x, position.y, position.z });
			}
			DarkLight::SetUsedShare(constants, eyes, kScaleX, kScaleY);
			float      off = 0.0f;
			const auto compare = [&](std::size_t a_row) {
				const auto &left = constants.rows[a_row], &right = expected[a_row];
				off = std::max({ off, std::abs(left.x - right.x), std::abs(left.y - right.y), std::abs(left.z - right.z), std::abs(left.w - right.w) });
			};
			for (const std::size_t place : { 0, 1, 2, 7, 8 }) {
				for (std::size_t row = 0; row < 4 * eyes; ++row)
					compare(place * eyes * 4 + row);
			}
			for (std::size_t eye = 0; eye < eyes; ++eye)
				compare(40 * eyes + eye);
			compare(42 * eyes + 1);
			compare(42 * eyes + 2);
			Check(off < 1e-3f, std::string(variant.name) + ": the camera from the game's table equals its constants (off by " + std::to_string(off) + ")");
		}
	}

	void TestMeter()
	{
		Gpu        gpu;
		const auto close = [](float a_left, float a_right) { return std::abs(a_left - a_right) < 0.002f; };
		const auto dimmed = std::exp(-1.5f);
		const auto image = gpu.RunMeter({ 0.8f * dimmed, 0.5f * dimmed, 0.3f * dimmed, 1.0f }, 1.5f);
		Check(!image.empty() && std::ranges::all_of(image, [&](const auto& a_pixel) { return close(a_pixel.x, 0.8f) && close(a_pixel.y, 0.5f) && close(a_pixel.z, 0.3f); }), "metering sees the brightness from before the darkness");
		const auto untouched = gpu.RunMeter({ 0.8f, 0.5f, 0.3f, 1.0f }, 0.0f);
		Check(!untouched.empty() && std::ranges::all_of(untouched, [&](const auto& a_pixel) { return close(a_pixel.x, 0.8f); }), "without darkness it sees the picture as it is");
		const auto deep = gpu.RunMeter({ 0.001f, 0.001f, 0.001f, 1.0f }, 9.0f);
		const auto counted = std::ranges::count_if(deep, [](const auto& a_pixel) { return a_pixel.x > 0.0f; });
		Check(counted > 0 && static_cast<std::size_t>(counted) * 50 < deep.size(), "the deepest darkness hardly counts (" + std::to_string(counted) + " pixels)");
	}

	void TestShader(const std::optional<std::filesystem::path>& a_reference)
	{
		Gpu gpu;
		Check(gpu.ready, "the software renderer starts");
		if (!gpu.ready)
			return;
		std::vector<std::vector<XMFLOAT4>> images;
		for (const Variant& variant : { Variant{ "flat", false, false }, Variant{ "flat_reverse", false, true }, Variant{ "vr", true, false }, Variant{ "vr_reverse", true, true } }) {
			const std::string name = variant.name;
			const auto        scene = MakeScene(variant);
			const auto*       code = variant.vr ? g_DarkLightCS_VR : g_DarkLightCS;
			const auto        size = variant.vr ? sizeof(g_DarkLightCS_VR) : sizeof(g_DarkLightCS);
			const auto        image = gpu.Run(code, size, scene, MakeFrame(true));
			Check(image.size() == kWidth * kHeight, name + ": the shader runs");
			if (image.empty())
				continue;

			std::size_t dark = 0, eyes = 0, touchedOutside = 0, broken = 0;
			for (UINT y = 0; y < kHeight; ++y) {
				for (UINT x = 0; x < kWidth; ++x) {
					const auto& pixel = image[y * kWidth + x];
					const bool  outside = static_cast<float>(x) >= kWidth * kScaleX || static_cast<float>(y) >= kHeight * kScaleY;
					broken += !std::isfinite(pixel.x + pixel.y + pixel.z) || pixel.x < 0.0f || std::abs(pixel.w - 0.25f) > 1e-3f;
					touchedOutside += outside && std::abs(pixel.x - 0.8f) > 1e-3f;
					dark += !outside && pixel.x < 0.4f;
					eyes += pixel.z > 0.31f;
				}
			}
			Check(broken == 0, name + ": every pixel is finite and keeps its alpha");
			Check(touchedOutside == 0, name + ": nothing outside the used part of the target changes");
			Check(dark > 500, name + ": the surroundings are dark (" + std::to_string(dark) + " pixels)");
			Check(eyes > 0, name + ": the eyes glow (" + std::to_string(eyes) + " pixels)");

			{
				auto nightly = MakeFrame(true);
				nightly.lightCount = 0;
				nightly.bodyCount = 0;
				nightly.night = { 1.6f, 1.6f, 0.8f };
				const auto open = gpu.Run(code, size, scene, nightly);
				const auto used = [&](const auto& a_image, auto&& a_check) {
					for (UINT y = 0; y < static_cast<UINT>(kHeight * kScaleY); ++y) {
						for (UINT x = 0; x < static_cast<UINT>(kWidth * kScaleX); ++x) {
							if (!a_check(a_image[y * kWidth + x]))
								return false;
						}
					}
					return true;
				};
				Check(used(open, [](const auto& a_pixel) { return std::abs(a_pixel.x - 0.8f * std::exp(-1.0f)) < 0.002f && std::abs(a_pixel.z - 0.3f * std::exp(-0.5f)) < 0.002f; }), name + ": the night dims everything alike, the sky included");
				nightly.nightClearing = 600.0f;
				const auto lit = gpu.Run(code, size, scene, nightly);
				const auto close = lit[static_cast<UINT>(kHeight * kScaleY - 1) * kWidth + 5].x;
				Check(close > 0.5f && lit[5].x < 0.3f, name + ": a light keeps the night away only close by (" + std::to_string(close) + " against " + std::to_string(lit[5].x) + ")");
			}
			if (!variant.vr) {
				auto pure = MakeFrame(true);
				pure.lightCount = 0;
				for (auto& body : pure.bodies) {
					body.solid = 2;
					body.smokeDensity = 0.02f;
					body.strength = 0.0f;
					body.glows[0].w = body.glows[1].w = 0.0f;
				}
				const auto  seen = gpu.Run(code, size, scene, pure);
				float       darkest = 1.0f, steepest = 0.0f;
				for (UINT y = 0; y < static_cast<UINT>(kHeight * kScaleY); ++y) {
					for (UINT x = 1; x < static_cast<UINT>(kWidth * kScaleX); ++x) {
						darkest = std::min(darkest, seen[y * kWidth + x].x);
						steepest = std::max(steepest, std::abs(seen[y * kWidth + x].x - seen[y * kWidth + x - 1].x));
					}
				}
				Check(darkest > 0.1f && darkest < 0.7f, name + ": pure darkness dims what is behind it and hides nothing (down to " + std::to_string(darkest) + " of 0.8)");
			}

			const auto withoutNormals = Compare(image, gpu.Run(code, size, scene, MakeFrame(false)));
			Check(withoutNormals.mean < 0.02, name + ": normals from depth come close to the shader suite's (mean " + std::to_string(withoutNormals.mean) + ")");

			if (a_reference) {
				std::ifstream     file(*a_reference / (name + ".cso"), std::ios::binary);
				const std::string reference{ std::istreambuf_iterator<char>(file), {} };
				const auto        expected = reference.empty() ? std::vector<XMFLOAT4>{} : gpu.Run(reference.data(), reference.size(), scene, ToOriginal(MakeFrame(true)));
				Check(!expected.empty(), name + ": the original shader runs");
				if (!expected.empty()) {
					const auto off = Compare(image, expected);
					Check(off.offShare < 0.002, name + ": same picture as the original (mean " + std::to_string(off.mean) + ", largest " + std::to_string(off.largest) + ", visibly off " + std::to_string(off.offShare * 100.0) + "%)");
					SaveImage(*a_reference / (name + "_original.ppm"), expected);
				}
				SaveImage(*a_reference / (name + "_standalone.ppm"), image);
			}
			images.push_back(image);
		}
		if (images.size() == 4) {
			Check(Compare(images[0], images[1]).offShare < 0.005, "flat: reversed depth gives the same picture");
			Check(Compare(images[2], images[3]).offShare < 0.005, "vr: reversed depth gives the same picture");
		}
	}
}

int main(int a_count, char** a_arguments)
{
	SetConsoleOutputCP(CP_UTF8);
	TestBodies();
	TestCamera();
	TestMeter();
	TestShader(a_count > 1 ? std::optional<std::filesystem::path>(a_arguments[1]) : std::nullopt);
	std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
