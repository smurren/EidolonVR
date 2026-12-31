#include "hmd-orientation.h"
#include <cmath>
#include <cstring>
#ifdef EIDOLON_WORLD
namespace {
bool ProperPose(const float (&m)[3][4]) {
    for (int i=0;i<3;++i) {
        if (!std::isfinite(m[i][3])) return false;
        for (int j=0;j<=i;++j) {
            float dot=0;
            for (int k=0;k<3;++k) dot+=m[i][k]*m[j][k];
            if (!(std::abs(dot-(i==j?1.f:0.f))<.001f)) return false;
        }
    }
    return m[0][0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1])+
           m[0][1]*(m[1][2]*m[2][0]-m[1][0]*m[2][2])+
           m[0][2]*(m[1][0]*m[2][1]-m[1][1]*m[2][0])>0;
}
}
#endif

bool OpenVrYawDegrees(const float (&deviceToTracking)[3][4], double& degrees) noexcept {
    // Rotate forward (0,0,-1) into tracking space. Camera yaw is
    // positive to the right, which moves world-forward landmarks left in RealD.
    const double right = -deviceToTracking[0][2];
    const double forward = deviceToTracking[2][2];
    const double horizontalSquared = right * right + forward * forward;
    if (!std::isfinite(horizontalSquared) || horizontalSquared < 1e-6 || horizontalSquared > 1.001)
        return false;
    constexpr double degreesPerRadian = 57.29577951308232;
    degrees = WrapYawDegrees(std::atan2(right, forward) * degreesPerRadian);
    return true;
}

HmdSnapshot HmdOrientation::Update(const float (&matrix)[3][4], bool tracked, DWORD sampledAt,
                                   bool requestRecenter) noexcept {
    HmdSnapshot pose;
    pose.sampledAt = sampledAt;
    if (++sequence_ == 0) ++sequence_;
    pose.sequence = sequence_;
    recenterPending_ |= requestRecenter;
#ifdef EIDOLON_WORLD
    LARGE_INTEGER sampled{};
    QueryPerformanceCounter(&sampled);
    pose.sampledQpc=sampled.QuadPart;
    pose.valid=tracked && ProperPose(matrix);
    // A straight-up/down gaze still has a valid 3-axis orientation. Defer
    // heading calibration until there is a horizontal forward component.
    if (pose.valid && !OpenVrYawDegrees(matrix,pose.rawDegrees)) {
        pose.valid=!recenterPending_;
        pose.rawDegrees=neutral_;
    }
#else
    pose.valid = tracked && OpenVrYawDegrees(matrix, pose.rawDegrees);
#endif
    if (pose.valid) {
        if (recenterPending_) {
            neutral_ = pose.rawDegrees;
#ifdef EIDOLON_WORLD
            for (int i=0;i<3;++i) center_[i]=matrix[i][3];
            pose.anchored=true;
#endif
            recenterPending_ = false;
        }
        pose.relativeDegrees = WrapYawDegrees(pose.rawDegrees - neutral_);
        pose.yaw = YawFromDegrees(pose.relativeDegrees);
        pose.changesYaw = pose.relativeDegrees != 0;
#ifdef EIDOLON_WORLD
        std::memcpy(pose.absolute,matrix,sizeof(matrix));
        // Recenter heading only so gravity still defines the horizon. For
        // column vectors the inverse is (N^T R)^T. Eidolon uses row vectors,
        // so the stored matrix is F N^T R F with F = diag(1,1,-1).
        const auto neutral=YawFromDegrees(neutral_);
        const float x=matrix[0][3]-center_[0],z=matrix[2][3]-center_[2];
        pose.displacement[0]=float(neutral.cosine*x+neutral.sine*z);
        pose.displacement[1]=matrix[1][3]-center_[1];
        pose.displacement[2]=float(neutral.sine*x-neutral.cosine*z);
        for (int j=0;j<3;++j) {
            const double sign=j==2?-1.:1.;
            pose.rotation[0][j]=float(sign*(neutral.cosine*matrix[0][j]+neutral.sine*matrix[2][j]));
            pose.rotation[1][j]=float(sign*matrix[1][j]);
            pose.rotation[2][j]=float(sign*(neutral.sine*matrix[0][j]-neutral.cosine*matrix[2][j]));
        }
#endif
    }
    AcquireSRWLockExclusive(&lock_);
    latest_ = pose;
    ReleaseSRWLockExclusive(&lock_);
    return pose;
}

bool HmdOrientation::TryLatch(DWORD now, HmdSnapshot& pose) noexcept {
    if (!TryAcquireSRWLockShared(&lock_)) return false;
    pose = latest_;
    ReleaseSRWLockShared(&lock_);
    return pose.valid && now - pose.sampledAt <= HmdPoseMaxAgeMs;
}
