// Offline tests: the creatures' names, and the shader on Direct3D's software renderer.
//   DarkLightTests [folder]
// With a folder of shaders compiled from the Open Shaders feature this came from (flat.cso, flat_reverse.cso, vr.cso, vr_reverse.cso), its
// picture is compared with theirs too.
#include "CreatureNames.h"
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
#include <optional>
#include <string>
#include <vector>

#include "shaders/DarkLightCS.h"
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

	void TestNames()
	{
		using namespace DarkLightCreatures;
		constexpr Rename                kind{ "Draugr", "Void Husk" };
		constexpr std::array<Rename, 4> ranks{ { kind, { "Draugr Overlord", "Void Shambler" }, { "Draugr Wight", "Void Ghoul" }, { "Draugr Wight Lord", "Void Wight" } } };
		Check(GetName("Draugr", ranks, kind) == "Void Husk", "a plain draugr is a Void Husk");
		Check(GetName("Draugr Wight Lord", ranks, kind) == "Void Wight", "a rank matches its whole name");
		Check(GetName("Patrol draugr Scout", ranks, kind) == "Patrol Void Husk Scout", "an unknown rank keeps the rest of its name");
		Check(GetName("Yrek Redtooth", ranks, kind).empty(), "an individual keeps their name");
		constexpr Rename russian{ "Драугр", "Husk" };
		Check(GetName("Старый драугр", {}, russian) == "Старый Husk", "a small Russian letter still matches");
		Check(GetName("Draugr", {}, { "", "Void Husk" }).empty(), "a record the load order lacks renames nothing");
		Check(GetLevelScale(1, 10.0f) == 1.0f && std::abs(GetLevelScale(34, 10.0f) - 4.3f) < 1e-4f, "strength grows with the level");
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
		frame.shroudReach = 300.0f;
		frame.shroudStrength = 1.5f;
		frame.smokeReach = 40.0f;
		frame.smokeDensity = 0.12f;
		frame.eyeColor = { 2.1f, 4.2f, 6.0f };
		frame.time = 123.4f;
		for (std::uint32_t i = 0; i < 3; ++i) {
			const Vector feet = kCamera + ahead * (320.0f + 180.0f * static_cast<float>(i)) + kRight * (150.0f * static_cast<float>(i) - 100.0f) - Vector{ 0, 0, 120 };
			const auto   first = frame.shroudCount * DarkLight::kMaxCapsulesPerShroud;
			frame.capsules[first] = { ToFloat3(feet + Vector{ 0, 0, 20 }), 10.0f, ToFloat3(feet + Vector{ 0, 0, 100 }), 0.0f };
			frame.capsules[first + 1] = { ToFloat3(feet + Vector{ 0, 0, 80 } - kRight * 25.0f), 4.0f, ToFloat3(feet + Vector{ 0, 0, 80 } + kRight * 25.0f), 0.0f };
			auto& shroud = frame.shrouds[frame.shroudCount++];
			shroud.center = ToFloat3(feet + Vector{ 0, 0, 60 });
			shroud.smokeRadius = 65.0f + 40.0f;
			shroud.boundRadius = 65.0f + 300.0f;
			shroud.eyeRadius = 0.8f;
			shroud.firstCapsule = first;
			shroud.capsuleCount = 2;
			shroud.blackBody = i == 1;
			shroud.reachScale = 1.0f;
			shroud.strengthScale = 1.0f + static_cast<float>(i);
			shroud.eyeHalo = 0.02f;
			shroud.airDarkness = i == 2 ? 0.5f : 1.0f;
			for (int eye = 0; eye < 2; ++eye) {
				const Vector position = feet + Vector{ 0, 0, 105 } + kRight * (eye ? 2.6f : -2.6f) - ahead * 11.0f;
				shroud.eyes[eye] = { position.x, position.y, position.z, 1.0f };
			}
		}
		frame.bufferSize[0] = kWidth;
		frame.bufferSize[1] = kHeight;
		frame.hasNormals = a_hasNormals;
		return frame;
	}

	class Gpu
	{
	public:
		Gpu()
		{
			constexpr auto kLevel = D3D_FEATURE_LEVEL_11_1;
			ready = SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &kLevel, 1, D3D11_SDK_VERSION, &device, nullptr, &context));
		}

		std::vector<XMFLOAT4> Run(const void* a_code, std::size_t a_size, const Scene& a_scene, const DarkLight::FrameData& a_frame)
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

			const auto withoutNormals = Compare(image, gpu.Run(code, size, scene, MakeFrame(false)));
			Check(withoutNormals.mean < 0.02, name + ": normals from depth come close to the shader suite's (mean " + std::to_string(withoutNormals.mean) + ")");

			if (a_reference) {
				std::ifstream     file(*a_reference / (name + ".cso"), std::ios::binary);
				const std::string reference{ std::istreambuf_iterator<char>(file), {} };
				const auto        expected = reference.empty() ? std::vector<XMFLOAT4>{} : gpu.Run(reference.data(), reference.size(), scene, MakeFrame(true));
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
	TestNames();
	TestShader(a_count > 1 ? std::optional<std::filesystem::path>(a_arguments[1]) : std::nullopt);
	std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
