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
        void begin(float b_stable_meas[9]);

        // Solves each magnet's Br, its field sign and the bias
        // between measurement and model prediction.
        // Safe to call again at runtime to re-zero
        void calibrate(float b_stable_meas[9]);

        // Takes single sample and runs the LM solver, moving
        // _joystick_pose towards the pose that fits the reading
        void update(float b_meas[9], uint32_t now_ms);

    private:
        // below SLOWDOWN_RESIDUAL threshold means the reading is already explained
        // and slow down the solver
        static constexpr float    SLOWDOWN_RESIDUAL  = 1.5f;  // rest residual is about 0.4， moving 1 ~ 3
        static constexpr float    SLOWDOWN_STEP      = 0.025f; // mm / rad per solve， resting is almost below 0.02
        static constexpr uint32_t SLOWDOWN_PERIOD_MS = 400;   // 2.5 solves per second

        Pose     _pose_zero = {};   // the pose that counts as "stick at rest"
        uint32_t _last_solve_ms = 0;
        bool     _slowed = false;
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
