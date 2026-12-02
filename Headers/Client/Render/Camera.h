//
// Created by fiona on 25/09/2025.
//

#ifndef PT_CAMERA_H
#define PT_CAMERA_H

struct FrustumPlane
{
    XMFLOAT3 Normal;
    float Distance;
};

class Camera
{
public:
    void Init(XMFLOAT3 pos, float pitch, float yaw);
    XMMATRIX GetViewMatrix() const;
    void SetRotation(XMFLOAT2 pitchYaw);
    void SetRotation(float pitch, float yaw);
    void Rotate(float deltaYaw, float deltaPitch);
    void GetBasis(XMFLOAT3& right, XMFLOAT3& up, XMFLOAT3& forward) const;
    void UpdateFrustum(const XMMATRIX& VP);
    bool IsBoundingSphereWithinFrustum(XMFLOAT3 pos, float radius, float nearPercent = 0.0f, float farPercent = 1.0f) const;
    void GetCameraCorners(XMFLOAT3* frustumCorners, float nearPercent, float farPercent) const;

    [[nodiscard]] XMFLOAT3 GetPosition() const { return m_pos; }
    [[nodiscard]] float GetPitch() const { return m_pitch; }
    [[nodiscard]] float GetYaw() const { return m_yaw; }

    void SetPosition(const XMFLOAT3& pos) { m_pos = pos; }
    void SetPosition(const float x, const float y, const float z) { m_pos = XMFLOAT3(x,y,z); }
    void AddPosition(const XMFLOAT3 offset) { m_pos.x += offset.x; m_pos.y += offset.y; m_pos.z += offset.z; }

private:
    XMFLOAT3 m_pos = XMFLOAT3(0,0,0);
    float m_pitch = 0.0f, m_yaw = 0.0f;
    XMVECTOR m_orientation{};

    FrustumPlane m_frustumPlanes[6]{};
    int m_nearIndex = -1, m_farIndex = -1;
};


#endif //PT_CAMERA_H