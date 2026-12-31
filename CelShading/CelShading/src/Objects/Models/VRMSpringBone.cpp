#include "Objects/Models/VRMSpringBone.h"
#include "Objects/Models/VRMSpringBoneLoader.h"
#include "Objects/Models/Skeleton.h"
#include "Core/Math.h"

#include <algorithm>
#include <cmath>

namespace Objects::Models
{
	using namespace DirectX;

	namespace
	{
		constexpr float kMaxDeltaTime = 0.05f; // フレーム落ち時の爆発防止上限（20fps相当）
		constexpr float kSettleDispSqEps = 1e-10f; // 静止スリープ判定の変位二乗しきい値
		constexpr int   kSettleFrameCount = 5;     // 連続静止フレーム数でスリープ

		// AssimpLoaderでaiProcess_ConvertToLeftHanded / aiProcess_MakeFeftHandedを
		// 指定している場合はtrue、指定していない場合はfalseにする
		constexpr bool kFlipColliderZ = false;

		XMVECTOR LoadColliderLocalPos(const XMFLOAT3& p)
		{
			return XMVectorSet(p.x, p.y, kFlipColliderZ ? -p.z : p.z, 0.0f);
		}

		// 正規化済みベクトル fromDir → toDir への最短回転クォータニオン（行ベクトル規約）
		XMVECTOR FromToRotation(FXMVECTOR fromDir, FXMVECTOR toDir)
		{
			const float cosTheta = std::clamp(XMVectorGetX(XMVector3Dot(fromDir, toDir)), -1.0f, 1.0f);
			if (cosTheta > 0.99999f) {
				return XMQuaternionIdentity();
			}

			if (cosTheta < -0.99999f) {
				// 180度反転: fromDir に直交する任意の軸を生成
				XMVECTOR ortho = XMVector3Cross(XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f), fromDir);
				if (XMVectorGetX(XMVector3LengthSq(ortho)) < 1e-6f) {
					ortho = XMVector3Cross(XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f), fromDir);
				}
				return XMQuaternionRotationAxis(XMVector3Normalize(ortho), MATH_PI);
			}

			const XMVECTOR cross = XMVector3Cross(fromDir, toDir);
			XMVECTOR q = XMVectorSet(
				XMVectorGetX(cross),
				XMVectorGetY(cross),
				XMVectorGetZ(cross),
				1.0f + cosTheta);
			return XMQuaternionNormalize(q);
		}
	}

	bool VRMSpringBone::LoadFromVRM(const std::wstring& vrmPath, const Skeleton& skeleton) {
		m_data = VRMSpringBoneData{};
		m_evalColliders.clear();
		m_needsReset = true;
		m_isSettled = false;
		m_settledFrames = 0;
		m_dirtyOnce = true;

		if (!VRMSpringBoneLoader::Load(vrmPath, skeleton, m_data)) {
			return false;
		}

		BuildDescendantTables(skeleton);
		m_evalColliders.resize(m_data.colliders.size());
		return true;
	}

	bool VRMSpringBone::HasSprings() const {
		return !m_data.groups.empty();
	}

	bool VRMSpringBone::IsVRM0() const {
		return m_data.isVRM0;
	}

	void VRMSpringBone::ResetPose() {
		m_needsReset = true;
		for (auto& group : m_data.groups) {
			for (auto& joint : group.joints) {
				joint.initialized = false;
			}
		}
	}

	void VRMSpringBone::WakeUp()
	{
		m_isSettled = false;
		m_settledFrames = 0;
		m_dirtyOnce = true;
	}

	bool VRMSpringBone::NeedsUpdate() const
	{
		if (!HasSprings()) return false;
		// Enable の ON/OFF 切り替え直後は1フレームだけ必ず評価して姿勢を反映する
		if (m_global.enabled != m_prevGlobalEnabled || m_dirtyOnce) return true;
		if (!m_global.enabled) return false;
		if (m_needsReset || m_global.windStrength > 1e-5f) return true;
		return !m_isSettled;
	}

	void VRMSpringBone::Update(
		float deltaTime,
		const Skeleton& skeleton,
		std::vector<XMMATRIX>& localTransforms,
		std::vector<XMMATRIX>& globalTransforms,
		const XMMATRIX& worldToModelRot)
	{
		if (!HasSprings()) return;

		const size_t nodeCount = skeleton.Nodes.size();
		if (localTransforms.size() != nodeCount || globalTransforms.size() != nodeCount) return;

		m_dirtyOnce = false;

		// 無効化された場合は現在ポーズのまま終了（次に有効化されたときは再初期化）
		if (!m_global.enabled) {
			if (m_prevGlobalEnabled) {
				ResetPose();
				m_dirtyOnce = false; // 今フレームの反映が完了したためクリア
			}
			m_prevGlobalEnabled = false;
			return;
		}
		if (!m_prevGlobalEnabled) {
			ResetPose();
			m_dirtyOnce = false;
		}
		m_prevGlobalEnabled = true;

		const float clampedDt = std::clamp(deltaTime, 0.0f, kMaxDeltaTime);
		const bool canIntegrate = (clampedDt > 1e-6f) && !m_needsReset;
		const int subSteps = canIntegrate ? std::clamp(m_global.subSteps, 1, 4) : 1;
		const float subDt = canIntegrate ? (clampedDt / static_cast<float>(subSteps)) : 0.0f;

		// 風方向をモデルローカル空間へ変換
		XMVECTOR windDirWorld = XMLoadFloat3(&m_global.windDir);
		if (XMVectorGetX(XMVector3LengthSq(windDirWorld)) > 1e-8f) {
			windDirWorld = XMVector3Normalize(windDirWorld);
		}
		else {
			windDirWorld = XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);
		}
		const XMVECTOR windDirModel = XMVector3Normalize(
			XMVector3TransformNormal(windDirWorld, worldToModelRot));

		float maxDispSq = 0.0f;
		bool anyJustInitialized = false;

		if (canIntegrate && m_global.enableColliders && !m_data.colliders.empty()) {
			UpdateColliders(globalTransforms);
		}

		for (int step = 0; step < subSteps; ++step) {
			if (canIntegrate) {
				m_windTime += subDt;
			}

			for (size_t g = 0; g < m_data.groups.size(); ++g) {
				auto& group = m_data.groups[g];
				if (!group.enabled) continue;

				const bool hasCenter = (group.centerNodeIndex >= 0
					&& static_cast<size_t>(group.centerNodeIndex) < nodeCount);
				const XMMATRIX centerToModel = hasCenter
					? globalTransforms[static_cast<size_t>(group.centerNodeIndex)]
					: XMMatrixIdentity();
				XMVECTOR det;
				const XMMATRIX modelToCenter = hasCenter
					? XMMatrixInverse(&det, centerToModel)
					: XMMatrixIdentity();

				for (size_t j = 0; j < group.joints.size(); ++j) {
					auto& joint = group.joints[j];
					const int nodeIdx = joint.nodeIndex;
					if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= nodeCount) continue;

					const int parentIdx = skeleton.Nodes[static_cast<size_t>(nodeIdx)].ParentIndex;
					const XMMATRIX parentGlobal = (parentIdx >= 0)
						? globalTransforms[static_cast<size_t>(parentIdx)]
						: XMMatrixIdentity();

					XMVECTOR baseScale, baseRot, baseTrans;
					if (!XMMatrixDecompose(&baseScale, &baseRot, &baseTrans, localTransforms[static_cast<size_t>(nodeIdx)])) {
						baseScale = XMVectorSet(1.0f, 1.0f, 1.0f, 0.0f);
						baseRot = XMQuaternionIdentity();
						baseTrans = XMVectorZero();
					}

					const XMVECTOR headPos = globalTransforms[static_cast<size_t>(nodeIdx)].r[3];
					const XMVECTOR initLocalRot = XMLoadFloat4(&joint.initialLocalRot);
					const XMVECTOR initLocalDir = XMLoadFloat3(&joint.initialLocalDir);

					// 復元力の基準方向（親の現在姿勢 × 初期ローカル回転でのボーン軸）
					const XMMATRIX restGlobal = XMMatrixRotationQuaternion(initLocalRot) * parentGlobal;
					XMVECTOR boneAxisModel = XMVector3TransformNormal(initLocalDir, restGlobal);
					if (XMVectorGetX(XMVector3LengthSq(boneAxisModel)) > 1e-8f) {
						boneAxisModel = XMVector3Normalize(boneAxisModel);
					}
					else {
						boneAxisModel = XMVectorSet(0.0f, -1.0f, 0.0f, 0.0f);
					}

					// 初回・リセット時は現在姿勢のテイル位置で初期化して終了
					if (!joint.initialized || !canIntegrate) {
						const XMVECTOR restTailModel = headPos + boneAxisModel * joint.boneLength;
						const XMVECTOR restTailCenter = XMVector3TransformCoord(restTailModel, modelToCenter);
						XMStoreFloat3(&joint.currentTail, restTailCenter);
						XMStoreFloat3(&joint.prevTail, restTailCenter);
						joint.initialized = true;
						anyJustInitialized = true;
						continue;
					}

					// 1. Verlet 積分（モデルローカル空間で計算）
					const XMVECTOR currTailModel = XMVector3TransformCoord(XMLoadFloat3(&joint.currentTail), centerToModel);
					const XMVECTOR prevTailModel = XMVector3TransformCoord(XMLoadFloat3(&joint.prevTail), centerToModel);

					// フレームレート・サブステップ数に依存しない空気抵抗減衰
					const float dragKeep = std::clamp(1.0f - joint.param.dragForce, 0.0f, 1.0f);
					const float damping = (dragKeep <= 0.0f) ? 0.0f : std::pow(dragKeep, subDt * 60.0f);
					const XMVECTOR inertia = (currTailModel - prevTailModel) * damping;

					// 復元力
					const XMVECTOR stiffnessForce = boneAxisModel * (joint.param.stiffness * subDt);

					// 重力（ワールド空間の向きをモデル空間へ変換）
					const XMVECTOR gravDirModel = XMVector3TransformNormal(
						XMLoadFloat3(&joint.param.gravityDir), worldToModelRot);
					XMVECTOR externalForce = gravDirModel * (joint.param.gravityPower * m_global.gravityScale);

					// 風（位置・グループごとの位相ずらしで自然な揺らぎを作る）
					if (m_global.windStrength > 1e-5f) {
						const float phase = static_cast<float>(g) * 0.7f + static_cast<float>(j) * 0.35f;
						const float wave = 0.4f + 0.6f * (0.5f + 0.5f * std::sin(m_windTime * m_global.windFrequency * MATH_TWO_PI + phase));
						externalForce = externalForce + windDirModel * (m_global.windStrength * wave);
					}
					externalForce = externalForce * subDt;

					XMVECTOR nextTailModel = currTailModel + inertia + stiffnessForce + externalForce;

					// 2. ボーン長制約
					XMVECTOR dirVec = nextTailModel - headPos;
					XMVECTOR newDirModel = (XMVectorGetX(XMVector3LengthSq(dirVec)) > 1e-8f)
						? XMVector3Normalize(dirVec)
						: boneAxisModel;
					nextTailModel = headPos + newDirModel * joint.boneLength;

					// 2.5. コライダー衝突解決 + 再長さ制約
					if (m_global.enableColliders && !group.colliderGroupIndices.empty()) {
						nextTailModel = ResolveCollisions(
							nextTailModel,
							headPos,
							boneAxisModel,
							joint.boneLength,
							joint.param.hitRadius,
							group);

						const XMVECTOR resolvedVec = nextTailModel - headPos;
						if (XMVectorGetX(XMVector3LengthSq(resolvedVec)) > 1e-8f) {
							newDirModel = XMVector3Normalize(resolvedVec);
						}
					}

					// 静止スリープ判定用の移動量記録
					const float dispSq = XMVectorGetX(XMVector3LengthSq(nextTailModel - currTailModel));
					if (dispSq > maxDispSq) maxDispSq = dispSq;

					// テイル履歴を更新
					joint.prevTail = joint.currentTail;
					XMStoreFloat3(&joint.currentTail, XMVector3TransformCoord(nextTailModel, modelToCenter));

					// 3. 回転クォータニオンを算出してローカル行列へ反映
					XMVECTOR parentS, parentR, parentT;
					if (!XMMatrixDecompose(&parentS, &parentR, &parentT, parentGlobal)) {
						parentR = XMQuaternionIdentity();
					}
					parentR = XMQuaternionNormalize(parentR);

					const XMVECTOR deltaWorldRot = FromToRotation(boneAxisModel, newDirModel);
					const XMVECTOR restGlobalRot = XMQuaternionMultiply(initLocalRot, parentR);
					const XMVECTOR newGlobalRot = XMQuaternionMultiply(restGlobalRot, deltaWorldRot);
					const XMVECTOR newLocalRot = XMQuaternionNormalize(
						XMQuaternionMultiply(newGlobalRot, XMQuaternionInverse(parentR)));

					localTransforms[static_cast<size_t>(nodeIdx)] =
						XMMatrixScalingFromVector(baseScale)
						* XMMatrixRotationQuaternion(newLocalRot)
						* XMMatrixTranslationFromVector(baseTrans);
					globalTransforms[static_cast<size_t>(nodeIdx)] =
						localTransforms[static_cast<size_t>(nodeIdx)] * parentGlobal;

					// 4. 子孫ノード（次ジョイントや付属メッシュ）へグローバル行列を伝播
					for (int descIdx : joint.descendantNodes) {
						const int descParent = skeleton.Nodes[static_cast<size_t>(descIdx)].ParentIndex;
						globalTransforms[static_cast<size_t>(descIdx)] =
							localTransforms[static_cast<size_t>(descIdx)]
							* globalTransforms[static_cast<size_t>(descParent)];
					}
				}
			}
		}

		m_needsReset = false;

		// 静止スリープ判定
		if (!canIntegrate || anyJustInitialized || m_global.windStrength > 1e-5f) {
			m_settledFrames = 0;
			m_isSettled = false;
		}
		else if (maxDispSq < kSettleDispSqEps) {
			if (++m_settledFrames >= kSettleFrameCount) {
				m_isSettled = true;
			}
		}
		else {
			m_settledFrames = 0;
			m_isSettled = false;
		}
	}

	void VRMSpringBone::UpdateColliders(const std::vector<XMMATRIX>& globalTransforms)
	{
		const size_t nodeCount = globalTransforms.size();
		const size_t colliderCount = m_data.colliders.size();
		if (m_evalColliders.size() != colliderCount) {
			m_evalColliders.resize(colliderCount);
		}

		for (size_t i = 0; i < colliderCount; ++i) {
			const auto& src = m_data.colliders[i];
			auto& dst = m_evalColliders[i];

			if (src.nodeIndex < 0 || static_cast<size_t>(src.nodeIndex) >= nodeCount || src.radius <= 0.0f) {
				dst.valid = false;
				continue;
			}

			const XMMATRIX& nodeGlobal = globalTransforms[static_cast<size_t>(src.nodeIndex)];

			// ノード行列の最大軸スケールを半径へ反映
			const float sx = XMVectorGetX(XMVector3Length(nodeGlobal.r[0]));
			const float sy = XMVectorGetX(XMVector3Length(nodeGlobal.r[1]));
			const float sz = XMVectorGetX(XMVector3Length(nodeGlobal.r[2]));
			const float maxScale = (std::max)(sx, (std::max)(sy, sz));

			dst.shape = src.shape;
			dst.radius = src.radius * maxScale;

			const XMVECTOR headModel = XMVector3TransformCoord(LoadColliderLocalPos(src.offset), nodeGlobal);
			XMStoreFloat3(&dst.head, headModel);

			if (src.shape == SpringColliderShape::Capsule) {
				const XMVECTOR tailModel = XMVector3TransformCoord(LoadColliderLocalPos(src.tail), nodeGlobal);
				XMStoreFloat3(&dst.tail, tailModel);
			}
			else {
				dst.tail = dst.head;
			}

			dst.valid = (dst.radius > 1e-6f);
		}
	}

	XMVECTOR VRMSpringBone::ResolveCollisions(
		FXMVECTOR tailPos,
		FXMVECTOR headPos,
		FXMVECTOR fallbackDir,
		float boneLength,
		float hitRadius,
		const SpringGroup& group) const
	{
		XMVECTOR nextTail = tailPos;

		for (size_t cgIdx : group.colliderGroupIndices) {
			if (cgIdx >= m_data.colliderGroups.size()) continue;
			const auto& cg = m_data.colliderGroups[cgIdx];

			for (size_t colIdx : cg.colliderIndices) {
				if (colIdx >= m_evalColliders.size()) continue;
				const auto& col = m_evalColliders[colIdx];
				if (!col.valid) continue;

				const float minDist = col.radius + (std::max)(hitRadius, 0.0f);
				if (minDist <= 1e-6f) continue;

				// Sphere は中心点、Capsule は線分 head-tail 上の最近接点を算出
				XMVECTOR closestPoint = XMLoadFloat3(&col.head);
				if (col.shape == SpringColliderShape::Capsule) {
					const XMVECTOR p0 = closestPoint;
					const XMVECTOR p1 = XMLoadFloat3(&col.tail);
					const XMVECTOR seg = p1 - p0;
					const float segLenSq = XMVectorGetX(XMVector3LengthSq(seg));
					if (segLenSq > 1e-8f) {
						const float t = std::clamp(
							XMVectorGetX(XMVector3Dot(nextTail - p0, seg)) / segLenSq,
							0.0f, 1.0f);
						closestPoint = p0 + seg * t;
					}
				}

				const XMVECTOR diff = nextTail - closestPoint;
				const float distSq = XMVectorGetX(XMVector3LengthSq(diff));
				if (distSq < minDist * minDist) {
					XMVECTOR pushDir;
					if (distSq > 1e-10f) {
						pushDir = diff * (1.0f / std::sqrt(distSq));
					}
					else {
						// コライダー中心と完全に重なった場合はボーン初期方向へ逃がす
						pushDir = fallbackDir;
					}

					// 球／カプセル表面へ押し出し、直後にボーン長制約を再適用
					nextTail = closestPoint + pushDir * minDist;
					const XMVECTOR toTail = nextTail - headPos;
					const XMVECTOR dir = (XMVectorGetX(XMVector3LengthSq(toTail)) > 1e-8f)
						? XMVector3Normalize(toTail)
						: fallbackDir;
					nextTail = headPos + dir * boneLength;
				}
			}
		}

		return nextTail;
	}

	SpringGlobalParams& VRMSpringBone::GetGlobalParams() { return m_global; }

	const SpringGlobalParams VRMSpringBone::GetGlobalParams() const { return m_global; }


	size_t VRMSpringBone::GetGroupCount() const { return m_data.groups.size(); }

	const SpringGroup& VRMSpringBone::GetGroup(size_t index) const {
		static const SpringGroup kDummy{};
		return index < m_data.groups.size()
			? m_data.groups[index]
			: kDummy;
	}

	size_t VRMSpringBone::GetColliderCount() const { return m_data.colliders.size(); }

	size_t VRMSpringBone::GetColliderGroupCount() const { return m_data.colliderGroups.size(); }


	void VRMSpringBone::SetGroupEnabled(size_t index, bool enabled) {
		if (index >= m_data.groups.size()) return;
		auto& group = m_data.groups[index];
		if (group.enabled == enabled) return;

		group.enabled = enabled;
		group.userModified = true;
		if (enabled) {
			for (auto & joint: group.joints) {
				joint.initialized = false;
			}
		}
	}

	void VRMSpringBone::SetGroupParam(size_t index, const SpringJointParam& param, bool markUserModified) {
		if (index >= m_data.groups.size()) return;
		auto& group = m_data.groups[index];
		group.groupParam = param;
		if (markUserModified) {
			group.userModified = true;
		}
		for (auto& joint : group.joints) {
			joint.param = param;
		}
	}

	void VRMSpringBone::ResetGroup(size_t index) {
		if (index >= m_data.groups.size()) return;
		auto& group = m_data.groups[index];
		group.enabled = true;
		group.userModified = false;
		group.groupParam = group.defaultGroupParam;
		for (auto& joint : group.joints) {
			joint.param = joint.defaultParam;
			joint.initialized = false;
		}
	}

	void VRMSpringBone::ResetAllGroups() {
		m_global = SpringGlobalParams{};
		for (size_t i = 0; i < m_data.groups.size(); ++i) {
			ResetGroup(i);
		}
		m_needsReset = true;
	}

	void VRMSpringBone::BuildDescendantTables(const Skeleton& skeleton)
	{
		const size_t nodeCount = skeleton.Nodes.size();
		std::vector<uint8_t> isDesc(nodeCount, 0);

		for (auto& group : m_data.groups) {
			// Skeleton::Nodes は親→子順なので、nodeIndex 昇順にして確実に親から処理する
			std::sort(group.joints.begin(), group.joints.end(),
				[](const SpringJoint& a, const SpringJoint& b) {
					return a.nodeIndex < b.nodeIndex;
				});

			for (auto& joint : group.joints) {
				joint.descendantNodes.clear();
				if (joint.nodeIndex < 0 || static_cast<size_t>(joint.nodeIndex) >= nodeCount) continue;

				std::fill(isDesc.begin(), isDesc.end(), 0);
				isDesc[static_cast<size_t>(joint.nodeIndex)] = 1;

				for (size_t i = static_cast<size_t>(joint.nodeIndex) + 1; i < nodeCount; ++i) {
					const int parent = skeleton.Nodes[i].ParentIndex;
					if (parent >= 0 && isDesc[static_cast<size_t>(parent)]) {
						isDesc[i] = 1;
						joint.descendantNodes.push_back(static_cast<int>(i));
					}
				}
			}
		}
	}

}