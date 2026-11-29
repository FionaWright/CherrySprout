//
// Created by fiona on 25/09/2025.
//

#include "System/pch.h"
#include "Render/Camera.h"
#include "Utils/SharedUtils.h"

void Camera::Init(const XMFLOAT3 pos, const float pitch, const float yaw)
{
    m_pos = pos;

    SetRotation(pitch, yaw);
}

XMMATRIX Camera::GetViewMatrix() const
{
    const XMVECTOR forward = XMVector3Rotate(XMVectorSet(0,0,1,0), m_orientation);
    const XMVECTOR up = XMVector3Rotate(XMVectorSet(0,1,0,0), m_orientation);

    const XMVECTOR positionVector = XMLoadFloat3(&m_pos);

    return XMMatrixLookToLH(positionVector, forward, up);
}

void Camera::SetRotation(const XMFLOAT2 pitchYaw)
{
    SetRotation(pitchYaw.x, pitchYaw.y);
}

void Camera::SetRotation(const float pitch, const float yaw)
{
    m_yaw = yaw;
    m_pitch = pitch;

    const XMVECTOR yawQuat =
        XMQuaternionRotationAxis(
            XMVectorSet(0.f, 1.f, 0.f, 0.f),
            yaw);

    const XMVECTOR pitchQuat =
        XMQuaternionRotationAxis(
            XMVectorSet(1.f, 0.f, 0.f, 0.f),
            pitch);

    m_orientation =
        XMQuaternionNormalize(
            XMQuaternionMultiply(
                pitchQuat,
                yawQuat));
}

void Camera::Rotate(const float deltaYaw, const float deltaPitch)
{
    m_yaw += deltaYaw;
    m_pitch += deltaPitch;
    SetRotation(m_pitch, m_yaw);
}

void Camera::GetBasis(XMFLOAT3& right, XMFLOAT3& up, XMFLOAT3& forward) const
{
    const XMVECTOR rightV =
        XMVector3Rotate(
            XMVectorSet(1.f, 0.f, 0.f, 0.f),
            m_orientation);

    const XMVECTOR upV =
        XMVector3Rotate(
            XMVectorSet(0.f, 1.f, 0.f, 0.f),
            m_orientation);

    const XMVECTOR forwardV =
    XMVector3Rotate(
        XMVectorSet(0.f, 0.f, 1.f, 0.f),
        m_orientation);

    XMStoreFloat3(&right, rightV);
    XMStoreFloat3(&up, upV);
    XMStoreFloat3(&forward, forwardV);
}

void Camera::UpdateFrustum(const XMMATRIX& VP)
{
    // Left Plane
    m_frustumPlanes[0].Normal.x = VP.r[0].m128_f32[3] + VP.r[0].m128_f32[0];
    m_frustumPlanes[0].Normal.y = VP.r[1].m128_f32[3] + VP.r[1].m128_f32[0];
    m_frustumPlanes[0].Normal.z = VP.r[2].m128_f32[3] + VP.r[2].m128_f32[0];
    m_frustumPlanes[0].Distance = VP.r[3].m128_f32[3] + VP.r[3].m128_f32[0];

    // Right Plane
    m_frustumPlanes[1].Normal.x = VP.r[0].m128_f32[3] - VP.r[0].m128_f32[0];
    m_frustumPlanes[1].Normal.y = VP.r[1].m128_f32[3] - VP.r[1].m128_f32[0];
    m_frustumPlanes[1].Normal.z = VP.r[2].m128_f32[3] - VP.r[2].m128_f32[0];
    m_frustumPlanes[1].Distance = VP.r[3].m128_f32[3] - VP.r[3].m128_f32[0];

    // Top Plane
    m_frustumPlanes[2].Normal.x = VP.r[0].m128_f32[3] - VP.r[0].m128_f32[1];
    m_frustumPlanes[2].Normal.y = VP.r[1].m128_f32[3] - VP.r[1].m128_f32[1];
    m_frustumPlanes[2].Normal.z = VP.r[2].m128_f32[3] - VP.r[2].m128_f32[1];
    m_frustumPlanes[2].Distance = VP.r[3].m128_f32[3] - VP.r[3].m128_f32[1];

    // Bottom Plane
    m_frustumPlanes[3].Normal.x = VP.r[0].m128_f32[3] + VP.r[0].m128_f32[1];
    m_frustumPlanes[3].Normal.y = VP.r[1].m128_f32[3] + VP.r[1].m128_f32[1];
    m_frustumPlanes[3].Normal.z = VP.r[2].m128_f32[3] + VP.r[2].m128_f32[1];
    m_frustumPlanes[3].Distance = VP.r[3].m128_f32[3] + VP.r[3].m128_f32[1];

    // Near Plane
    m_frustumPlanes[4].Normal.x = VP.r[0].m128_f32[2];
    m_frustumPlanes[4].Normal.y = VP.r[1].m128_f32[2];
    m_frustumPlanes[4].Normal.z = VP.r[2].m128_f32[2];
    m_frustumPlanes[4].Distance = VP.r[3].m128_f32[2];
    m_nearIndex = 4;

    // Far Plane
    m_frustumPlanes[5].Normal.x = VP.r[0].m128_f32[3] - VP.r[0].m128_f32[2];
    m_frustumPlanes[5].Normal.y = VP.r[1].m128_f32[3] - VP.r[1].m128_f32[2];
    m_frustumPlanes[5].Normal.z = VP.r[2].m128_f32[3] - VP.r[2].m128_f32[2];
    m_frustumPlanes[5].Distance = VP.r[3].m128_f32[3] - VP.r[3].m128_f32[2];
    m_farIndex = 5;

    // Normalize the planes
    for (int i = 0; i < 6; ++i)
    {
        m_frustumPlanes[i].Distance /= length(m_frustumPlanes[i].Normal);
        m_frustumPlanes[i].Normal = normalize(m_frustumPlanes[i].Normal);
    }    
}

// NearPercent = 0.5 means consider only the further half of the frustum
bool Camera::IsBoundingSphereWithinFrustum(const XMFLOAT3 pos, const float radius, const float nearPercent, const float farPercent) const
{    
    const float nearFarDist = m_frustumPlanes[m_farIndex].Distance - m_frustumPlanes[m_nearIndex].Distance;

    for (int i = 0; i < 6; ++i)
    {
        float bonusDist = 0;
        if (i == m_nearIndex)
            bonusDist = nearFarDist * nearPercent;
        else if (i == m_farIndex)
            bonusDist = -nearFarDist * (1 - farPercent);

        const float distanceToPlane = dot(m_frustumPlanes[i].Normal, pos) + m_frustumPlanes[i].Distance + bonusDist;
        if (distanceToPlane < -radius)
            return false;
    }

    return true;
}

/*
void Camera::GetCameraCorners(XMFLOAT3* frustumCorners, float nearPercent, float farPercent)
{
    auto Intersection = [](const CameraPlane& p1, const CameraPlane& p2, const CameraPlane& p3, float& nearFarOffset) -> XMFLOAT3
        {
            XMFLOAT3 u = Cross(p2.Normal, p3.Normal);
            float denom = Dot(p1.Normal, u);
            XMFLOAT3 point = Divide(
                Add(Mult(Cross(p2.Normal, p3.Normal), p1.Distance),
                    Add(Mult(Cross(p3.Normal, p1.Normal), p2.Distance),
                        Mult(Cross(p1.Normal, p2.Normal), p3.Distance + nearFarOffset))), denom);
            return point;
        };

    float nearFarDist = SettingsManager::ms_Dynamic.FarPlane - SettingsManager::ms_Dynamic.NearPlane;
    float nearOffset = nearFarDist * nearPercent;
    float farOffset = -nearFarDist * (1 - farPercent);

    frustumCorners[0] = Intersection(m_frustumPlanes[0], m_frustumPlanes[2], m_frustumPlanes[4], nearOffset); // Left, Top, Near
    frustumCorners[1] = Intersection(m_frustumPlanes[0], m_frustumPlanes[3], m_frustumPlanes[4], nearOffset); // Left, Bottom, Near
    frustumCorners[2] = Intersection(m_frustumPlanes[1], m_frustumPlanes[2], m_frustumPlanes[4], nearOffset); // Right, Top, Near
    frustumCorners[3] = Intersection(m_frustumPlanes[1], m_frustumPlanes[3], m_frustumPlanes[4], nearOffset); // Right, Bottom, Near

    frustumCorners[4] = Intersection(m_frustumPlanes[0], m_frustumPlanes[2], m_frustumPlanes[5], farOffset); // Left, Top, Far
    frustumCorners[5] = Intersection(m_frustumPlanes[0], m_frustumPlanes[3], m_frustumPlanes[5], farOffset); // Left, Bottom, Far
    frustumCorners[6] = Intersection(m_frustumPlanes[1], m_frustumPlanes[2], m_frustumPlanes[5], farOffset); // Right, Top, Far
    frustumCorners[7] = Intersection(m_frustumPlanes[1], m_frustumPlanes[3], m_frustumPlanes[5], farOffset); // Right, Bottom, Far
}

void Camera::GetBoundingBoxFromDir(const XMFLOAT3& origin, const XMFLOAT3& dir, float nearPercent, float farPercent, float& width, float& height, float& nearDist, float& farDist)
{   
    XMFLOAT3 frustumCorners[8];
    GetCameraCorners(&frustumCorners[0], nearPercent, farPercent);

    XMFLOAT3 forwardBasis = Normalize(dir);
    if (Equals(forwardBasis, XMFLOAT3(0, -1, 0)))
        forwardBasis = Normalize(XMFLOAT3(0.01f, -1, 0.01f));
    
    XMFLOAT3 rightBasis = Normalize(Cross(forwardBasis, XMFLOAT3(0, 1, 0)));
    XMFLOAT3 upBasis = Normalize(Cross(forwardBasis, rightBasis));

    nearDist = INFINITY;
    farDist = -INFINITY;
    float maxX = -INFINITY, maxY = -INFINITY;

    for (int i = 0; i < 8; i++)
    {
        //XMFLOAT3 p = Subtract(frustumCorners[i], origin);
        XMFLOAT3 p = frustumCorners[i];
        XMFLOAT3 pTransformed = Add(Add(Mult(rightBasis, p.x), Mult(upBasis, p.y)), Mult(forwardBasis, p.z));

        maxX = std::max(maxX, abs(pTransformed.x));
        maxY = std::max(maxY, abs(pTransformed.y));

        nearDist = std::min(nearDist, pTransformed.z);
        farDist = std::max(farDist, pTransformed.z);
    }

    width = 2 * maxX;
    height = 2 * maxY;
}

void Camera::GetBoundingSphereFromDir(float nearPercent, float farPercent, float& width, float& height, float& nearDist, float& farDist)
{
    XMFLOAT3 frustumCorners[8];
    GetCameraCorners(&frustumCorners[0], nearPercent, farPercent);

    XMFLOAT3 center = XMFLOAT3_ZERO;
    for (int i = 0; i < 8; i++)
    {
        center = Add(center, frustumCorners[i]);
    }
    center = Divide(center, 8);

    float maxMag = 0;
    for (int i = 0; i < 8; i++)
    {
        float mag = Magnitude(Subtract(frustumCorners[i], center));
        maxMag = std::max(maxMag, mag);
    }

    width = 2 * maxMag;
    height = 2 * maxMag;
    nearDist = center.z - maxMag;
    farDist = center.z + maxMag;
}
*/