#pragma once

#include <string>

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/display/display.h"
#include "esphome/components/time/real_time_clock.h"

#include "ships.h"

namespace esphome {
namespace elite_clock {

struct Theme {
  const char *name;
  Color ship;    // ship wireframe
  Color text;    // clock + general text
  Color accent;  // ship name, messages
  Color frame;   // border lines
  Color stars;   // starfield
};

enum EffectMode : uint8_t { EFFECT_NONE = 0, EFFECT_HYPERSPACE = 1, EFFECT_EXPLOSION = 2, EFFECT_BOTH = 3 };
enum Phase : uint8_t { PHASE_SHOW, PHASE_LASER, PHASE_EXPLODE, PHASE_HYPERSPACE, PHASE_DOCK, PHASE_TUNNEL };
enum GameState : uint8_t { GAME_OFF, GAME_FLY, GAME_DOCKED, GAME_CRASH, GAME_OVER };
enum RenderMode : uint8_t { RENDER_WIREFRAME = 0, RENDER_SHADED = 1, RENDER_SHADED_EDGES = 2 };

class EliteClock : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_time(time::RealTimeClock *t) { this->time_ = t; }
  void set_fallback_time(time::RealTimeClock *t) { this->fallback_time_ = t; }

  /// Call from the display lambda: id(elite).draw(it);
  void draw(display::Display &it);

  // ---- ships ----
  void set_ship(int index, bool animate = true);
  bool set_ship_by_name(const std::string &name);
  void next_ship();
  void prev_ship();
  void random_ship();
  void explode();  // blow up the current ship, then hyperspace to the next
  bool set_effect_by_name(const std::string &name);
  void set_hourly_explosion(bool v) { this->hourly_ = v; }
  void set_lasers(bool v) { this->lasers_ = v; }
  void set_random_colour(bool v);
  void set_ip_address(const std::string &ip);
  bool set_render_mode_by_name(const std::string &name);
  int ship_index() const { return this->ship_; }
  Color ship_colour() const { return this->ship_col_(); }  // e.g. for the status LED
  std::string ship_name() const { return SHIPS[(this->phase_ == PHASE_HYPERSPACE || this->phase_ == PHASE_TUNNEL) ? this->pending_ : this->ship_].name; }
  static int ship_count() { return NUM_SHIPS; }

  // ---- settings (normally driven from Home Assistant entities) ----
  void set_commander(const std::string &name) { this->commander_ = name; }
  void set_auto_cycle(bool v) { this->auto_cycle_ = v; this->last_change_ = millis(); }
  void set_cycle_minutes(float m) { this->cycle_ms_ = (uint32_t) (m * 60000.0f); }
  void set_cycle_random(bool v) { this->cycle_random_ = v; }
  void set_rotation_speed(float s) { this->rot_speed_ = s; }
  bool set_theme_by_name(const std::string &name);
  void set_use_24h(bool v) { this->use_24h_ = v; }
  void set_hidden_lines(bool v) { this->hidden_lines_ = v; }
  void set_starfield(bool v) { this->starfield_ = v; }
  void set_show_info(bool v) { this->show_info_ = v; }
  bool show_info() const { return this->show_info_; }
  void set_exec_font(bool v) { this->exec_font_ = v; }
  void set_show_date(bool v) { this->show_date_ = v; }
  void set_scanner(bool v) { this->scanner_ = v; }
  bool scanner() const { return this->scanner_; }
  void show_message(const std::string &msg, float seconds = 10.0f);
  void clear_message() { this->message_.clear(); }

  // ---- docking minigame (swipe up, or the "Docking Game" button in HA) ----
  void start_dock_game();
  void stop_dock_game();
  bool dock_game_active() const { return this->game_ != GAME_OFF; }
  int dock_best() const { return this->game_best_; }

  // ---- touch (wire up from the touchscreen triggers) ----
  void touch_start(int x, int y);
  void touch_move(int x, int y);
  void touch_end();

 protected:
  void prepare_ship_();
  int next_index_() const;
  void change_ship_(int index, bool force_explode = false, bool allow_dock = true);
  bool is_station_(int index) const;
  void update_dock_();
  void draw_tunnel_(display::Display &it);
  void line_clipped_(display::Display &it, float x1, float y1, float x2, float y2, Color c);
  void fill_poly_clipped_(display::Display &it, const float *xs, const float *ys, int n, Color c,
                          bool even_odd = false);
  void start_explosion_();
  void update_phase_();
  void draw_explosion_(display::Display &it);
  void draw_hyperspace_(display::Display &it);
  void draw_lasers_(display::Display &it);
  bool get_time_(ESPTime &t);
  void update_motion_(float dt);
  void draw_stars_(display::Display &it, float dt, float boost = 1.0f);
  void draw_ship_(display::Display &it);
  void new_dock_round_();
  void update_game_(float dt);
  void draw_game_view_(display::Display &it, float dt);
  void draw_game_hud_(display::Display &it);
  void draw_text_(display::Display &it, int x, int y, const char *s, int scale, Color c, bool clock_font = false);
  void draw_text_centered_(display::Display &it, int cx, int y, const char *s, int scale, Color c,
                           bool clock_font = false);
  void draw_text_right_(display::Display &it, int rx, int y, const char *s, int scale, Color c);
  void info_line_(char *buf, size_t len);
  // radar scanner (replaces the big clock when switched on)
  void init_contacts_();
  void update_contacts_(float dt);
  void contact_screen_(int k, int &px, int &py, int &ty) const;
  int pick_contact_(int x, int y) const;
  void draw_scanner_(display::Display &it, const Theme &th, bool valid, ESPTime &t);

  time::RealTimeClock *time_{nullptr};
  time::RealTimeClock *fallback_time_{nullptr};

  // state
  int ship_{0};
  float m_[3][3];               // ship orientation matrix
  float dist_{1000.0f};         // current camera distance
  float target_dist_{1000.0f};  // resting camera distance
  float fly_t_{1.0f};           // 0..1 fly-in animation progress
  float face_pt_[32][3];        // a point on each face (for back-face culling)
  float face_n_[32][3];         // face normals used for culling and lighting
  uint8_t edge_f_[96][2];       // the faces either side of each edge
  uint8_t num_faces_{0};
  float tumble_[3]{0.55f, 0.30f, 0.12f};  // rotation rates about x, y, z (rad/s at speed 5)
  // shaded mode: each face as an ordered polygon, plus closed detail loops (vents, slots)
  static const int MAX_FACES = 16, MAX_POLY = 12, MAX_LOOPS = 12;
  uint8_t face_poly_[MAX_FACES][MAX_POLY];
  uint8_t face_np_[MAX_FACES];
  uint8_t loop_v_[MAX_LOOPS][MAX_POLY];
  uint8_t loop_n_[MAX_LOOPS];
  uint8_t loop_face_[MAX_LOOPS];
  uint8_t num_loops_{0};
  bool can_shade_{false};
  bool build_geo_faces_();
  bool build_logo_faces_();
  bool logo_plate_{false};  // faces 0/1 are the Elite logo's flat plate (top/bottom), drawn under the box
  bool faces_fit_hull_() const;
  // docking
  float dock_q0_[4];
  float dock_d0_{0}, dock_front_{0};
  uint32_t last_frame_{0};
  uint32_t fly_start_{0};
  uint32_t fps_t0_{0};
  uint32_t fps_frames_{0};
  uint32_t last_change_{0};
  uint16_t frame_count_{0};

  struct Star { float x, y, z; };
  static const int NUM_STARS = 48;
  Star stars_[NUM_STARS];

  // settings
  std::string commander_{"Jameson"};
  bool auto_cycle_{true};
  uint32_t cycle_ms_{5 * 60000};
  bool cycle_random_{false};
  float rot_speed_{5.0f};
  int theme_{0};
  bool use_24h_{true};
  bool hidden_lines_{true};
  bool starfield_{true};
  bool show_info_{true};
  bool exec_font_{false};
  bool show_date_{true};

  // effects
  uint8_t effect_{EFFECT_BOTH};
  bool hourly_{true};
  bool lasers_{true};
  bool random_colour_{false};
  int colour_idx_{-1};
  Color ship_colour_;
  Color ship_col_() const;
  std::string ip_;
  uint32_t ip_t0_{0};
  uint8_t render_mode_{RENDER_WIREFRAME};
  int last_hour_{-1};
  Phase phase_{PHASE_SHOW};
  uint32_t phase_start_{0};
  int pending_{0};
  bool pending_hyper_{false};
  struct Debris { float mx, my, mz, ax, ay, az, vx, vy, vz, kx, ky, kz, spin; };
  static const int MAX_DEBRIS = 48;
  Debris debris_[MAX_DEBRIS];
  int num_debris_{0};
  struct Particle { float vx, vy, vz; uint8_t c; };
  static const int NUM_PARTICLES = 72;
  Particle particles_[NUM_PARTICLES];
  float boom_cz_{0};
  float boom_r_{0};

  // docking minigame
  GameState game_{GAME_OFF};
  uint32_t game_t0_{0};       // start of the current game state
  int game_saved_ship_{0};    // ship to go back to afterwards
  int game_level_{1};
  int game_score_{0};
  int game_best_{0};
  float game_off_[2]{0, 0};   // station centre relative to our flight path (object units)
  float game_drift_[2]{0, 0}; // station's sideways drift (units/s)
  float game_speed_{0};       // closing speed (units/s)
  float game_roll_{0};        // station roll angle (rad)
  float game_spin_{0};        // station roll rate (rad/s)
  bool game_thrust_{false};
  const char *game_reason_{""};
  float view_off_[2]{0, 0};   // camera-space offset applied by draw_ship_()
  // radar scanner: contact 0 is the ship on view (dead ahead), the rest drift around us
  struct Contact { int ship; float ang, rad, w, hp, hw, hamp; uint8_t col; };
  static const int NUM_CONTACTS = 5;
  Contact contacts_[NUM_CONTACTS];
  float scan_t_{0};
  bool scanner_{false};
  int target_{-1};  // contact tapped on the scanner, about to fly in
  uint32_t target_t0_{0};

  std::string message_;
  uint32_t message_until_{0};

  // touch tracking
  bool touching_{false};
  bool long_fired_{false};
  int touch_x0_{0}, touch_y0_{0}, touch_x_{0}, touch_y_{0};
  uint32_t touch_t0_{0};
};

}  // namespace elite_clock
}  // namespace esphome
