#pragma once
#include <DirectXMath.h>
#include <cstdint>
#include <string>
#include <vector>

struct Skeleton;

namespace Objects::Models {
	enum class SpringColliderShape : uint8_t
	{
		Sphere = 0,
		Capsule,
	};

	struct SpringCollider
	{
		int nodeIndex = -1; // Skeleton::Nodes のインデックス
		SpringColliderShape shape = SpringColliderShape::Sphere;
		DirectX::XMFLOAT3 offset = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 tail = { 0.0f, 0.0f, 0.0f }; // Capsule のみ使用
		float radius = 0.0f;
	};

	struct SpringColliderGroup
	{
		std::string name;
		std::vector<size_t> colliderIndices;
	};

	struct SpringJointParam
	{
		float stiffness = 1.0f; // 復元力
		float gravityPower = 0.0f; // 重力強度
		DirectX::XMFLOAT3 gravityDir = { 0.0f, -1.0f, 0.0f };
		float dragForce = 0.4f; // 空気抵抗
		float hitRadius = 0.02f; // 当たり判定半径[m]
	};

	struct SpringJoint
	{
		int nodeIndex = -1; // 回転させる対象ノード(Skeleton::Nodes)
		int childNodeIndex = -1; // 子ノード(末端は-1，仮想ボーン長で補完)
		float boneLength = 0.07f; // モデルローカル空間でのボーン長[m]

		DirectX::XMFLOAT3 initialLocalDir = { 0.0f, -1.0f, 0.0f }; // 初期姿勢での自ノードローカル空間のボーン方向
		DirectX::XMFLOAT4 initialLocalRot = { 0.0f, 0.0f, 0.0f, 1.0f }; // 初期姿勢のローカル回転クォータニオン

		// Verlet積分用(モデルローカル空間 or center ノード空間) 
		DirectX::XMFLOAT3 currentTail = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 prevTail = { 0.0f, 0.0f, 0.0f };
		bool initialized = false;

		SpringJointParam param = {};
		SpringJointParam defaultParam = {};

		std::vector<int>descendantNodes; // このジョイントは以下の子孫ノード
	};

	struct SpringGroup
	{
		std::string name;
		int centerNodeIndex = -1; // -1ならモデルルート空間
		std::vector<SpringJoint> joints; // 親→子の順で格納
		std::vector<size_t> colliderGroupIndices;

		// GUIでのグループ一括編集用パラメータ
		SpringJointParam groupParam = {};
		SpringJointParam defaultGroupParam = {};
		bool enabled = true;
		bool userModified = false;
	};

	struct SpringGlobalParams
	{
		bool enabled = true;
		bool enableColliders = true;
		float gravityScale = 1.0f;
		DirectX::XMFLOAT3 windDir = { 1.0f,0.0f, 0.0f };
		float windStrength = 0.0f;
		float windFrequency = 1.5f;
		int subSteps = 2;
	};

	// ローダーとランタイムの間で受け渡すロード済みデータ
	struct VRMSpringBoneData
	{
		bool isVRM0 = false;
		std::vector<SpringCollider> colliders;
		std::vector<SpringColliderGroup> colliderGroups;
		std::vector<SpringGroup> groups;
	};

	class VRMSpringBone
	{
	public:
		bool LoadFromVRM(const std::wstring& vrmPath, const Skeleton& skeleton);

		bool HasSprings() const;
		bool IsVRM0() const;

		void ResetPose();

		// 毎フレームの物理更新と globalTransforms への反映
		void Update(
			float deltaTime,
			const Skeleton & skeleton,
			std::vector<DirectX::XMMATRIX>&localTransforms,
			std::vector<DirectX::XMMATRIX>&globalTransforms,
			const DirectX::XMMATRIX & worldToModelRot);

		// 静止スリープ判定込みでポーズ更新が必要かを返す
		bool NeedsUpdate() const;

		// GUI から外部パラメータを変更した際にスリープを解除する
		void WakeUp();

		// GUI向けアクセサ
		SpringGlobalParams& GetGlobalParams();
		const SpringGlobalParams GetGlobalParams() const;

		size_t GetGroupCount() const;
		const SpringGroup& GetGroup(size_t index) const;
		size_t GetColliderCount() const;
		size_t GetColliderGroupCount() const;

		void SetGroupEnabled(size_t index, bool enabled);
		void SetGroupParam(size_t index, const SpringJointParam& param, bool markUserModified = true);
		void ResetGroup(size_t index);
		void ResetAllGroups();

	private:
		struct EvaluatedCollider
		{
			SpringColliderShape shape = SpringColliderShape::Sphere;
			DirectX::XMFLOAT3 head = { 0.0f, 0.0f, 0.0f };
			DirectX::XMFLOAT3 tail = { 0.0f, 0.0f, 0.0f };
			float radius = 0.0f;
			bool valid = false;
		};

		void BuildDescendantTables(const Skeleton& skeleton);
		void UpdateColliders(const std::vector<DirectX::XMMATRIX>& globalTransforms);
		DirectX::XMVECTOR ResolveCollisions(
			DirectX::FXMVECTOR tailPos,
			DirectX::FXMVECTOR headPos,
			DirectX::FXMVECTOR fallbackDir,
			float boneLength,
			float hitRadius,
			const SpringGroup& group) const;

		VRMSpringBoneData m_data;
		SpringGlobalParams m_global;
		std::vector<EvaluatedCollider> m_evalColliders;
		bool m_needsReset = true;
		float m_windTime = 0.0f;
		bool m_prevGlobalEnabled = true;
		bool m_dirtyOnce = false;
		bool m_isSettled = false;
		int m_settledFrames = 0;
	};
}