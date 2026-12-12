#pragma once

#include <cstdint>


class Motion {
    public:
        struct Pose { // DO NOT MODIFY STRUCTURE EVER
            float x, y, z;
            float rx, ry, rz;
        };

        Motion();
        // ~Motion();

        // Latest solve result, relative to the calibrated zero
        Pose getPose() {
            Pose out = _joystick_pose;
            for (int i = 0; i < 6; i++) ((float *)&out)[i] -= ((float *)&_pose_zero)[i];
            return out;
        };

        // calibration results, written by calibrate() and kept by the caller
        void getCalibration(float br[3], float zero[6]) const;

        // residual of the last update, for the debug log. Small means the pose
        // explains the reading, it is what the skip logic and logs look at
        float getResidual() const { return _last_residual; };

        // setup, call while the joystick is untouched
        void begin(float b_stable_meas[9], uint32_t now_ms);

        // Solves each magnet's Br, its field sign and the bias
        // between measurement and model prediction.
        // Safe to call again at runtime to re-zero
        void calibrate(float b_stable_meas[9], uint32_t now_ms);

        // Takes single sample and runs the LM solver, moving
        // _joystick_pose towards the pose that fits the reading
        void update(float b_meas[9], uint32_t now_ms);

        enum class ZeroRecordStatus : uint8_t {
            Idle,
            Pending, // waiting for the stick to be steady
            Done,    // zero captured, see getCalibration
            Timeout  // stick never steady
        };

        ZeroRecordStatus getZeroRecordStatus() const { return _zero_state; }

    private:

        // below SLOWDOWN_RESIDUAL threshold means the reading is already explained
        // and slow down the solver
        static constexpr float    SLOWDOWN_RESIDUAL  = 0.8f;  // rest residual is about 0.4， moving 1 ~ 3
        static constexpr float    SLOWDOWN_STEP      = 0.025f; // mm / rad per solve， resting is almost below 0.02
        static constexpr uint32_t SLOWDOWN_PERIOD_MS = 160;   // 6.25 solves per second

        // the zero capture starts when calibrate() runs and waits for the stick
        // to settle, a stick held in the air simply times out
        static constexpr uint32_t ZERO_CAPTURE_TIMEOUT_MS = 10000;
        static constexpr uint8_t  ZERO_CAPTURE_QUIET      = 10; // 10 quiet samples in a row

        ZeroRecordStatus _zero_state = ZeroRecordStatus::Idle;
        uint32_t   _zero_start_ms = 0;
        uint8_t    _zero_quiet_count = 0;
        Pose     _pose_zero = {};   // the pose that counts as "stick at rest"

        bool     _slowed = false;
        
        uint32_t _last_solve_ms = 0;
        float    _last_residual = 0.0f;
        float    _last_step = 0.0f;     // how far the last solve moved

        float _residualOf(const Pose &pose, float b_meas[3][3]);

        // for better readability
        typedef float vector[3];
        typedef float point[3];
        typedef float field[3];

        // the neighbouring magnet is about 29 mm away, their share of the field is very low
        // so not merging them for 3x faster LM solve
        static constexpr bool MERGE_NEIGHBOUR_MAGNETS = true;

        struct Magnet {
            /*** Magnetic ***/

            float br; // mT
            float b_sign; // sign of the N/S pole

            /*** Position and orientation ***/

            struct MagPose {
                float x, y, z;
                float rx, ry, rz;
            };
            MagPose base; // base position and orientation
            vector pm;    // p is pivot, m is magnet base xyz point
            // float vel[6]; // vx, vy, vz, vrx, vry, vrz
        } _mag[3];

        struct JacobianMatrix {
            float j[9][6]; // 9 rows, 6 columns
            float j_transpose[6][9]; // 6 rows, 9 columns
            float jtj[6][6];
            float jtj_damped[6][6]; // jtj + lambdaI
            // float jtj_inv[6][6];

            void solve(); // solve jt, jtj after j has been filled
            void damp(float lambda); // get jtj + lambdaI
        } _j_mats;

        // previous pose is designed for velocity and pose estimation
        // seems to be not practical, not going to use it
        Pose _joystick_pose/*, _joystick_pose_prev*/;
        field _b_bias[3];

        float _calcBr(float bz, float R, float L);
        void _recordAutoZero(uint32_t now_ms);

        // single magnet to single sensor
        void _solveForward(const uint8_t mag_idx, const uint8_t sensor_idx,
                           Magnet::MagPose pose, field out_predicted);
        // three magnets to one sensor
        void _solveForward(const uint8_t sensor_idx, Magnet::MagPose pose[3], field sensor_field);

        // convert a joystick pose to a single magnet pose
        Magnet::MagPose _getMagPose(const uint8_t mag_idx, const Pose &joystick_pose);

        // update _j_mats.j (NOTE: only fit for nearby joystick pose)
        void _solveJacobianMat(const Pose &joystick_pose, field b_predict[3]);

        // solve (JtJ + λI) delta = Jt r. return false if A is not positive definite
        bool _cholesky(const float A[6][6], const float b[6], Pose &delta);

        void _solveLM(field b_meas[3], Pose &out_delta);
};
