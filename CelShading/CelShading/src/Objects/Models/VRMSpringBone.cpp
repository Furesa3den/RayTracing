#include "Objects/Models/VRMSpringBone.h"
#include "Objects/Models/VRMSpringBoneLoader.h"

namespace Objects::Models
{
	bool VRMSpringBone::LoadFromVRM(const std::wstring& vrmPath, const Skeleton& skeleton) {
		m_data = VRMSpringBoneData{};
		m_needsReset = true;
		return VRMSpringBoneLoader::Load(vrmPath, skeleton, m_data);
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

}