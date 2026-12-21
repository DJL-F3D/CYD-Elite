#include "elite_clock.h"
#include "font.h"

#include <cmath>
#include <cstring>
#include <algorithm>
#include <utility>

#include "esphome/core/log.h"

namespace esphome {
namespace elite_clock {

static const char *const TAG = "elite_clock";

// ---------------------------------------------------------------------------
// Screen layout (320 x 240 landscape)
// ---------------------------------------------------------------------------
static const int SCREEN_W = 320;
static const int SCREEN_H = 240;
static const int DIVIDER_Y = 177;               // line between space view and clock
static const int VIEW_X = 1, VIEW_Y = 1;        // space view (inside the frame)
static const int VIEW_W = SCREEN_W - 2, VIEW_H = DIVIDER_Y - 1;
static const int SHIP_CX = SCREEN_W / 2;        // ship projection centre
static const int SHIP_CY = 90;
static const float FOCAL = 256.0f;              // perspective focal length (pixels)
static const float SHIP_SCREEN_RADIUS = 60.0f;  // resting projected radius of a ship
static const float LOGO_ZOOM = 1.5f;              // the Elite logo is shown this much closer
static const float FLY_IN_SECONDS = 1.6f;
static const uint32_t LASER_MS = 750;
static const uint32_t EXPLODE_MS = 1500;
static const uint32_t HYPERSPACE_MS = 1300;
static const uint32_t DOCK_MS = 3600;
static const uint32_t TUNNEL_MS = 1600;

static const char *const RENDER_NAMES[] = {"Wireframe", "Shaded", "Shaded + Edges"};

static const char *const EFFECT_NAMES[] = {"None", "Hyperspace", "Explosion", "Explosion + Hyperspace"};

// ---------------------------------------------------------------------------
// Colour themes. Order must match the "Colour Theme" select in the YAML.
// ---------------------------------------------------------------------------
static const Theme THEMES[] = {
    // name                ship                      text                      accent                    frame                     stars
    {"Classic", Color(255, 255, 255), Color(255, 255, 255), Color(255, 255, 255), Color(255, 255, 255), Color(170, 170, 170)},
    {"Second Processor", Color(0, 255, 255), Color(255, 255, 0), Color(255, 0, 0), Color(255, 255, 0), Color(255, 255, 255)},
    {"Amber", Color(255, 176, 0), Color(255, 176, 0), Color(255, 220, 100), Color(180, 110, 0), Color(150, 100, 0)},
    {"Green Screen", Color(51, 255, 51), Color(51, 255, 51), Color(180, 255, 180), Color(0, 150, 0), Color(0, 140, 0)},
    {"Dangerous", Color(255, 113, 0), Color(255, 140, 30), Color(90, 200, 255), Color(255, 113, 0), Color(200, 200, 200)},
};
static const int NUM_THEMES = sizeof(THEMES) / sizeof(THEMES[0]);

// Bright colours for "Random Ship Colour"
static const Color RANDOM_COLOURS[] = {
    Color(255, 60, 60),   Color(255, 140, 0),   Color(255, 230, 0),   Color(160, 255, 40),
    Color(40, 255, 120),  Color(0, 255, 255),   Color(80, 170, 255),  Color(170, 120, 255),
    Color(255, 80, 255),  Color(255, 120, 180), Color(255, 255, 255), Color(255, 200, 120),
};
static const int NUM_RANDOM_COLOURS = sizeof(RANDOM_COLOURS) / sizeof(RANDOM_COLOURS[0]);
static const uint32_t IP_SHOW_MS = 30000;
// radar scanner, in the clock panel
static const int SCAN_CX = 209, SCAN_CY = 209;  // centre
static const int SCAN_RX = 100, SCAN_RY = 24;   // half-width and half-height of the ellipse
static const float SCAN_STALK = 16.0f;          // stalk length for a contact at full height
static const uint32_t SCAN_TARGET_MS = 700;     // how long a tapped blip shows as targeted

// Laser power -> description (Elite's laser power units)
static const char *laser_name(uint8_t p) {
  if (p == 0)
    return "None";
  if (p <= 2)
    return "Pulse";
  if (p <= 4)
    return "Beam";
  return "Military";
}

// ---------------------------------------------------------------------------
// Small matrix helpers
// ---------------------------------------------------------------------------
static void mat_identity(float m[3][3]) {
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++)
      m[i][j] = (i == j) ? 1.0f : 0.0f;
}

// m = R(axis, angle) * m, rotating about a world axis (0=x, 1=y, 2=z)
static void mat_rotate(float m[3][3], int axis, float a) {
  float c = cosf(a), s = sinf(a);
  int p = (axis + 1) % 3, q = (axis + 2) % 3;
  for (int j = 0; j < 3; j++) {
    float u = m[p][j], v = m[q][j];
    m[p][j] = c * u - s * v;
    m[q][j] = s * u + c * v;
  }
}

// Re-orthonormalise the rows (stops floating-point drift squashing the ship)
static void mat_orthonormalise(float m[3][3]) {
  auto norm = [](float *v) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-6f) {
      v[0] /= l;
      v[1] /= l;
      v[2] /= l;
    }
  };
  norm(m[0]);
  float d = m[0][0] * m[1][0] + m[0][1] * m[1][1] + m[0][2] * m[1][2];
  for (int i = 0; i < 3; i++)
    m[1][i] -= d * m[0][i];
  norm(m[1]);
  m[2][0] = m[0][1] * m[1][2] - m[0][2] * m[1][1];
  m[2][1] = m[0][2] * m[1][0] - m[0][0] * m[1][2];
  m[2][2] = m[0][0] * m[1][1] - m[0][1] * m[1][0];
}

static inline void mat_apply(const float m[3][3], float x, float y, float z, float *out) {
  out[0] = m[0][0] * x + m[0][1] * y + m[0][2] * z;
  out[1] = m[1][0] * x + m[1][1] * y + m[1][2] * z;
  out[2] = m[2][0] * x + m[2][1] * y + m[2][2] * z;
}

static float frand() { return (float) (random_uint32() & 0xFFFF) / 65535.0f; }

// Quaternion helpers (w, x, y, z) for the smooth docking alignment
static void mat_to_quat(const float m[3][3], float q[4]) {
  float tr = m[0][0] + m[1][1] + m[2][2];
  if (tr > 0) {
    float s = sqrtf(tr + 1.0f) * 2;
    q[0] = 0.25f * s;
    q[1] = (m[2][1] - m[1][2]) / s;
    q[2] = (m[0][2] - m[2][0]) / s;
    q[3] = (m[1][0] - m[0][1]) / s;
  } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
    float s = sqrtf(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2;
    q[0] = (m[2][1] - m[1][2]) / s;
    q[1] = 0.25f * s;
    q[2] = (m[0][1] + m[1][0]) / s;
    q[3] = (m[0][2] + m[2][0]) / s;
  } else if (m[1][1] > m[2][2]) {
    float s = sqrtf(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2;
    q[0] = (m[0][2] - m[2][0]) / s;
    q[1] = (m[0][1] + m[1][0]) / s;
    q[2] = 0.25f * s;
    q[3] = (m[1][2] + m[2][1]) / s;
  } else {
    float s = sqrtf(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2;
    q[0] = (m[1][0] - m[0][1]) / s;
    q[1] = (m[0][2] + m[2][0]) / s;
    q[2] = (m[1][2] + m[2][1]) / s;
    q[3] = 0.25f * s;
  }
}

static void quat_to_mat(const float q[4], float m[3][3]) {
  float w = q[0], x = q[1], y = q[2], z = q[3];
  m[0][0] = 1 - 2 * (y * y + z * z);
  m[0][1] = 2 * (x * y - z * w);
  m[0][2] = 2 * (x * z + y * w);
  m[1][0] = 2 * (x * y + z * w);
  m[1][1] = 1 - 2 * (x * x + z * z);
  m[1][2] = 2 * (y * z - x * w);
  m[2][0] = 2 * (x * z - y * w);
  m[2][1] = 2 * (y * z + x * w);
  m[2][2] = 1 - 2 * (x * x + y * y);
}

static void quat_slerp(const float a[4], const float b_in[4], float t, float out[4]) {
  float b[4] = {b_in[0], b_in[1], b_in[2], b_in[3]};
  float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (d < 0) {
    d = -d;
    for (float &v : b)
      v = -v;
  }
  float wa, wb;
  if (d > 0.9995f) {
    wa = 1 - t;
    wb = t;
  } else {
    float th = acosf(d), s = sinf(th);
    wa = sinf((1 - t) * th) / s;
    wb = sinf(t * th) / s;
  }
  float l = 0;
  for (int i = 0; i < 4; i++) {
    out[i] = wa * a[i] + wb * b[i];
    l += out[i] * out[i];
  }
  l = sqrtf(l);
  for (int i = 0; i < 4; i++)
    out[i] /= l;
}

// ---------------------------------------------------------------------------
// Component
// ---------------------------------------------------------------------------
void EliteClock::setup() {
  for (auto &s : this->stars_) {
    s.x = frand() * 2.0f - 1.0f;
    s.y = frand() * 2.0f - 1.0f;
    s.z = 0.05f + frand() * 0.95f;
  }
  this->set_ship(0, true);
  this->init_contacts_();
  this->last_frame_ = millis();
}

void EliteClock::dump_config() {
  ESP_LOGCONFIG(TAG, "Elite Clock:");
  ESP_LOGCONFIG(TAG, "  Ships: %d", NUM_SHIPS);
  ESP_LOGCONFIG(TAG, "  Commander: %s", this->commander_.c_str());
}

void EliteClock::loop() {
  if (this->game_ != GAME_OFF) {
    ESPTime now;
    if (this->get_time_(now))
      this->last_hour_ = now.hour;  // no hourly explosion straight after the game
    return;  // the minigame owns the screen and the touch input
  }
  // Automatic ship cycling
  if (this->auto_cycle_ && this->cycle_ms_ > 0 && millis() - this->last_change_ >= this->cycle_ms_) {
    this->change_ship_(this->next_index_());
  }
  // On the hour: blow up the current ship and jump to the next
  ESPTime now;
  if (this->get_time_(now)) {
    if (this->last_hour_ < 0) {
      this->last_hour_ = now.hour;  // first valid time after boot: don't fire
    } else if (now.hour != this->last_hour_ && now.minute == 0) {
      this->last_hour_ = now.hour;
      if (this->hourly_) {
        ESP_LOGI(TAG, "On the hour: explosion!");
        this->change_ship_(this->next_index_(), true, true);  // stations dock instead
      }
    }
  }
  // A blip tapped on the scanner flies in after a moment's targeting
  if (this->target_ >= 0 && millis() - this->target_t0_ >= SCAN_TARGET_MS) {
    int s = this->contacts_[this->target_].ship;
    this->target_ = -1;
    if (this->phase_ == PHASE_SHOW)
      this->change_ship_(s);
  }
  // Long press on the touchscreen toggles the ship info line
  if (this->touching_ && !this->long_fired_ && millis() - this->touch_t0_ > 900) {
    int dx = this->touch_x_ - this->touch_x0_, dy = this->touch_y_ - this->touch_y0_;
    if (dx * dx + dy * dy < 25 * 25) {
      this->long_fired_ = true;
      this->show_info_ = !this->show_info_;
      this->show_message(this->show_info_ ? "Ship info on" : "Ship info off", 2);
      ESP_LOGD(TAG, "Long press: ship info %s", this->show_info_ ? "on" : "off");
    }
  }
}

void EliteClock::set_ship(int index, bool animate) {
  if (index < 0)
    index = NUM_SHIPS - 1;
  if (index >= NUM_SHIPS)
    index = 0;
  this->ship_ = index;
  this->last_change_ = millis();
  this->prepare_ship_();
  // Start roughly facing the viewer, at a random attitude
  mat_identity(this->m_);
  mat_rotate(this->m_, 1, 3.14159f);  // face the camera
  mat_rotate(this->m_, 2, frand() * 6.2832f);
  mat_rotate(this->m_, 0, (frand() - 0.5f) * 1.2f);
  mat_rotate(this->m_, 1, (frand() - 0.5f) * 1.2f);
  // ...and tumble in a random direction: shuffle the three rates across the axes,
  // with random signs (the overall speed stays the same)
  const float base[3] = {0.55f, 0.30f, 0.14f};
  int order[3] = {0, 1, 2};
  for (int i = 2; i > 0; i--) {
    int j = random_uint32() % (i + 1);
    int tmp = order[i];
    order[i] = order[j];
    order[j] = tmp;
  }
  for (int a = 0; a < 3; a++) {
    float r = base[order[a]];  // speed is set by Rotation Speed; only the direction is random
    this->tumble_[a] = (random_uint32() & 1) ? r : -r;
  }
  this->fly_t_ = animate ? 0.0f : 1.0f;
  this->fly_start_ = millis();
  // new random colour for each ship (never the same twice in a row)
  int ci = this->colour_idx_;
  while (ci == this->colour_idx_)
    ci = random_uint32() % NUM_RANDOM_COLOURS;
  this->colour_idx_ = ci;
  this->dist_ = this->target_dist_ * (animate ? 15.0f : 1.0f);  // avoid a one-frame flash at full size
  ESP_LOGD(TAG, "Ship: %s", SHIPS[index].name);
}

bool EliteClock::set_ship_by_name(const std::string &name) {
  for (int i = 0; i < NUM_SHIPS; i++) {
    if (name == SHIPS[i].name) {
      if (i != this->ship_)
        this->change_ship_(i);
      return true;
    }
  }
  return false;
}

void EliteClock::next_ship() { this->change_ship_(this->ship_ + 1); }
void EliteClock::prev_ship() { this->change_ship_(this->ship_ - 1); }
void EliteClock::random_ship() {
  int n = this->ship_;
  if (NUM_SHIPS > 1)
    while (n == this->ship_)
      n = random_uint32() % NUM_SHIPS;
  this->change_ship_(n);
}
void EliteClock::explode() { this->change_ship_(this->next_index_(), true, false); }

int EliteClock::next_index_() const {
  if (!this->cycle_random_ || NUM_SHIPS < 2)
    return (this->ship_ + 1) % NUM_SHIPS;
  int n = this->ship_;
  while (n == this->ship_)
    n = random_uint32() % NUM_SHIPS;
  return n;
}

Color EliteClock::ship_col_() const {
  return (this->random_colour_ && this->colour_idx_ >= 0) ? RANDOM_COLOURS[this->colour_idx_] : THEMES[this->theme_].ship;
}

void EliteClock::set_random_colour(bool v) {
  this->random_colour_ = v;
  if (v && this->colour_idx_ < 0)
    this->colour_idx_ = random_uint32() % NUM_RANDOM_COLOURS;
}

void EliteClock::set_ip_address(const std::string &ip) {
  if (ip.empty() || ip == "0.0.0.0")
    return;
  if (this->ip_.empty())
    this->ip_t0_ = millis();  // first address after boot: show it for 30 s
  this->ip_ = ip;
}

bool EliteClock::is_station_(int index) const {
  const char *n = SHIPS[index].name;
  return strcmp(n, "Coriolis Station") == 0 || strcmp(n, "Dodo Station") == 0;
}

bool EliteClock::set_render_mode_by_name(const std::string &name) {
  for (int i = 0; i < 3; i++) {
    if (name == RENDER_NAMES[i]) {
      this->render_mode_ = i;
      return true;
    }
  }
  return false;
}

bool EliteClock::set_effect_by_name(const std::string &name) {
  for (int i = 0; i < 4; i++) {
    if (name == EFFECT_NAMES[i]) {
      this->effect_ = i;
      return true;
    }
  }
  return false;
}

// Route every ship change through the explosion / hyperspace sequence
void EliteClock::change_ship_(int index, bool force_explode, bool allow_dock) {
  if (index < 0)
    index = NUM_SHIPS - 1;
  if (index >= NUM_SHIPS)
    index = 0;
  this->last_change_ = millis();
  if (this->game_ != GAME_OFF) {
    this->game_saved_ship_ = index;  // show it once the game is over
    return;
  }
  // If the new ship is out there on the scanner, the old one takes its place
  if (index != this->ship_) {
    for (int k = 1; k < NUM_CONTACTS; k++) {
      if (this->contacts_[k].ship == index) {
        this->contacts_[k].ship = this->ship_;
        break;
      }
    }
  }
  if (this->phase_ != PHASE_SHOW) {
    this->pending_ = index;  // already mid-effect: just retarget
    return;
  }
  uint8_t eff = force_explode ? EFFECT_BOTH : this->effect_;
  this->pending_ = index;
  this->pending_hyper_ = eff & EFFECT_HYPERSPACE;
  this->phase_start_ = millis();
  if (allow_dock && eff != EFFECT_NONE && this->is_station_(this->ship_)) {
    // Leaving a space station: fly in through the docking slot instead
    mat_to_quat(this->m_, this->dock_q0_);
    this->dock_d0_ = this->dist_;
    const ShipBlueprint &s = SHIPS[this->ship_];
    float front = 0;
    for (int i = 0; i < s.num_verts; i++)
      if (s.verts[i].z > front)
        front = s.verts[i].z;
    this->dock_front_ = front;
    this->phase_ = PHASE_DOCK;
    ESP_LOGD(TAG, "Docking");
  } else if ((eff & EFFECT_EXPLOSION) && this->lasers_) {
    this->phase_ = PHASE_LASER;  // shoot it first
  } else if (eff & EFFECT_EXPLOSION) {
    this->start_explosion_();
    this->phase_ = PHASE_EXPLODE;
  } else if (eff & EFFECT_HYPERSPACE) {
    this->phase_ = PHASE_HYPERSPACE;
  } else {
    this->set_ship(index);
  }
}

void EliteClock::update_phase_() {
  uint32_t el = millis() - this->phase_start_;
  if (this->phase_ == PHASE_DOCK) {
    if (el >= DOCK_MS) {
      this->phase_ = PHASE_TUNNEL;
      this->phase_start_ = millis();
    } else {
      this->update_dock_();
    }
  } else if (this->phase_ == PHASE_TUNNEL && el >= TUNNEL_MS) {
    this->phase_ = PHASE_SHOW;
    this->set_ship(this->pending_);
  } else if (this->phase_ == PHASE_LASER && el >= LASER_MS) {
    this->start_explosion_();
    this->phase_ = PHASE_EXPLODE;
    this->phase_start_ = millis();
  } else if (this->phase_ == PHASE_EXPLODE && el >= EXPLODE_MS) {
    if (this->pending_hyper_) {
      this->phase_ = PHASE_HYPERSPACE;
      this->phase_start_ = millis();
    } else {
      this->phase_ = PHASE_SHOW;
      this->set_ship(this->pending_);
    }
  } else if (this->phase_ == PHASE_HYPERSPACE && el >= HYPERSPACE_MS) {
    this->phase_ = PHASE_SHOW;
    this->set_ship(this->pending_);
  }
}

static float frand_s() { return (float) (random_uint32() & 0xFFFF) / 32767.5f - 1.0f; }

// Break the ship into flying edges plus a particle cloud (camera space)
void EliteClock::start_explosion_() {
  const ShipBlueprint &s = SHIPS[this->ship_];
  static float cv[64][3];
  for (int i = 0; i < s.num_verts && i < 64; i++) {
    mat_apply(this->m_, s.verts[i].x, s.verts[i].y, s.verts[i].z, cv[i]);
    cv[i][2] += this->dist_;
  }
  const float r = s.radius;
  this->boom_cz_ = this->dist_;
  this->boom_r_ = r;
  this->num_debris_ = 0;
  for (int i = 0; i < s.num_edges && this->num_debris_ < MAX_DEBRIS; i++) {
    const ShipEdge &e = s.edges[i];
    if (e.v1 >= 64 || e.v2 >= 64)
      continue;
    Debris &d = this->debris_[this->num_debris_++];
    d.mx = (cv[e.v1][0] + cv[e.v2][0]) * 0.5f;
    d.my = (cv[e.v1][1] + cv[e.v2][1]) * 0.5f;
    d.mz = (cv[e.v1][2] + cv[e.v2][2]) * 0.5f;
    d.ax = cv[e.v1][0] - d.mx;
    d.ay = cv[e.v1][1] - d.my;
    d.az = cv[e.v1][2] - d.mz;
    // fly outwards from the ship's centre, with some randomness
    float ox = d.mx, oy = d.my, oz = d.mz - this->dist_;
    float l = sqrtf(ox * ox + oy * oy + oz * oz) + 1.0f;
    float sp = r * (0.35f + frand() * 0.9f);
    d.vx = ox / l * sp + frand_s() * r * 0.25f;
    d.vy = oy / l * sp + frand_s() * r * 0.25f;
    d.vz = oz / l * sp + frand_s() * r * 0.25f;
    // random spin axis
    d.kx = frand_s();
    d.ky = frand_s();
    d.kz = frand_s();
    float kl = sqrtf(d.kx * d.kx + d.ky * d.ky + d.kz * d.kz) + 1e-3f;
    d.kx /= kl;
    d.ky /= kl;
    d.kz /= kl;
    d.spin = 3.0f + frand() * 9.0f;
  }
  for (auto &p : this->particles_) {
    float x = frand_s(), y = frand_s(), z = frand_s();
    float l = sqrtf(x * x + y * y + z * z) + 1e-3f;
    float sp = r * (0.2f + frand() * 1.2f);
    p.vx = x / l * sp;
    p.vy = y / l * sp;
    p.vz = z / l * sp;
    p.c = random_uint32() % 3;
  }
}

void EliteClock::draw_explosion_(display::Display &it) {
  const Theme &th = THEMES[this->theme_];
  float t = (millis() - this->phase_start_) / (float) EXPLODE_MS;  // 0..1
  float ts = t * EXPLODE_MS / 1000.0f;                              // seconds
  it.start_clipping(display::Rect(VIEW_X, VIEW_Y, VIEW_W, VIEW_H));

  // flash + shockwave ring
  int cx = SHIP_CX, cy = SHIP_CY;
  if (t < 0.06f) {
    int fr = (int) (this->boom_r_ * FOCAL / this->boom_cz_ * (0.3f + t * 10.0f));
    it.filled_circle(cx, cy, fr, Color(255, 255, 255));
  }
  if (t < 0.5f)
    it.circle(cx, cy, (int) (8 + t * 2.0f * 190.0f), th.accent);

  // tumbling debris: each edge spins about a random axis as it flies outward
  for (int i = 0; i < this->num_debris_; i++) {
    // fade out by dropping pieces as the explosion ages
    if (t > 0.45f && ((i * 37) % 100) < (t - 0.45f) * 180.0f)
      continue;
    const Debris &d = this->debris_[i];
    float ang = d.spin * ts, c = cosf(ang), s = sinf(ang);
    // Rodrigues rotation of the half-edge vector a about k
    float kd = d.kx * d.ax + d.ky * d.ay + d.kz * d.az;
    float cx_ = d.ky * d.az - d.kz * d.ay, cy_ = d.kz * d.ax - d.kx * d.az, cz_ = d.kx * d.ay - d.ky * d.ax;
    float rx = d.ax * c + cx_ * s + d.kx * kd * (1 - c);
    float ry = d.ay * c + cy_ * s + d.ky * kd * (1 - c);
    float rz = d.az * c + cz_ * s + d.kz * kd * (1 - c);
    float mx = d.mx + d.vx * ts, my = d.my + d.vy * ts, mz = d.mz + d.vz * ts;
    float z1 = mz + rz, z2 = mz - rz;
    if (z1 < 1.0f || z2 < 1.0f)
      continue;
    int x1 = SHIP_CX + (int) ((mx + rx) * FOCAL / z1), y1 = SHIP_CY - (int) ((my + ry) * FOCAL / z1);
    int x2 = SHIP_CX + (int) ((mx - rx) * FOCAL / z2), y2 = SHIP_CY - (int) ((my - ry) * FOCAL / z2);
    it.line(x1, y1, x2, y2, this->ship_col_());
  }

  // particle cloud, flickering between colours
  for (int i = 0; i < NUM_PARTICLES; i++) {
    if (t > 0.6f && (i % 10) < (t - 0.6f) * 25.0f)
      continue;
    const Particle &p = this->particles_[i];
    float z = this->boom_cz_ + p.vz * ts;
    if (z < 1.0f)
      continue;
    int x = SHIP_CX + (int) (p.vx * ts * FOCAL / z), y = SHIP_CY - (int) (p.vy * ts * FOCAL / z);
    uint8_t ci = (p.c + (millis() / 80)) % 3;
    Color col = ci == 0 ? this->ship_col_() : (ci == 1 ? th.accent : Color(255, 255, 255));
    if (t < 0.35f)
      it.filled_rectangle(x, y, 2, 2, col);
    else
      it.draw_pixel_at(x, y, col);
  }
  it.end_clipping();
}

// Elite-style hyperspace: concentric rings rushing out from the centre
void EliteClock::draw_hyperspace_(display::Display &it) {
  const Theme &th = THEMES[this->theme_];
  float t = (millis() - this->phase_start_) / (float) HYPERSPACE_MS;  // 0..1
  it.start_clipping(display::Rect(VIEW_X, VIEW_Y, VIEW_W, VIEW_H));
  const int rings = 9;
  for (int i = 0; i < rings; i++) {
    float f = fmodf(t * 2.2f + (float) i / rings, 1.0f);
    int r = (int) (4.0f + f * f * 210.0f);
    it.circle(SHIP_CX, SHIP_CY, r, (i % 2) ? th.ship : th.accent);
  }
  it.end_clipping();
}

// Elite-style laser fire: sights in the middle, flickering beams from the
// bottom corners of the space view converging on the target
void EliteClock::draw_lasers_(display::Display &it) {
  const Theme &th = THEMES[this->theme_];
  const int cx = SHIP_CX, cy = SHIP_CY;
  // sights
  it.horizontal_line(cx - 26, cy, 16, th.text);
  it.horizontal_line(cx + 11, cy, 16, th.text);
  it.vertical_line(cx, cy - 22, 14, th.text);
  it.vertical_line(cx, cy + 9, 14, th.text);
  // beams flicker on alternate 60 ms slices, like the original
  if ((millis() / 60) % 2 == 0) {
    int tx = cx + (int) (random_uint32() % 13) - 6;
    int ty = cy + (int) (random_uint32() % 9) - 4;
    const int by = VIEW_Y + VIEW_H - 1;
    const int lx = VIEW_X + 36, rx = VIEW_X + VIEW_W - 37;
    it.start_clipping(display::Rect(VIEW_X, VIEW_Y, VIEW_W, VIEW_H));
    for (int k = 0; k < 6; k += 2) {
      it.line(lx + k, by, tx, ty, th.accent);
      it.line(rx - k, by, tx, ty, th.accent);
    }
    // sparks where the beams hit
    for (int k = 0; k < 6; k++) {
      int sx = tx + (int) (random_uint32() % 11) - 5, sy = ty + (int) (random_uint32() % 11) - 5;
      it.filled_rectangle(sx, sy, 2, 2, Color(255, 255, 255));
    }
    it.end_clipping();
  }
}

// Docking: swing the slot round to face us while the station keeps rolling,
// then accelerate in through the slot
void EliteClock::update_dock_() {
  float t = (millis() - this->phase_start_) / (float) DOCK_MS;  // 0..1
  float secs = t * DOCK_MS / 1000.0f;
  // target attitude: slot (+z face) towards the camera, rolling about the view axis
  float th = 0.9f * secs, c = cosf(th), s = sinf(th);
  float tm[3][3] = {{-c, -s, 0}, {-s, c, 0}, {0, 0, -1}};
  float qt[4], q[4];
  mat_to_quat(tm, qt);
  float a = t / 0.4f;
  if (a > 1)
    a = 1;
  a = a * a * (3 - 2 * a);  // smoothstep
  quat_slerp(this->dock_q0_, qt, a, q);
  quat_to_mat(q, this->m_);
  // distance: drift a little closer while aligning, then accelerate through the slot
  float d_mid = this->dock_d0_ * 0.8f;
  float d_end = this->dock_front_ + 2.5f;
  if (t < 0.4f) {
    this->dist_ = this->dock_d0_ + (d_mid - this->dock_d0_) * a;
  } else {
    float u = (t - 0.4f) / 0.5f;  // arrive at 90%, so the slot fills the view before the tunnel
    if (u > 1)
      u = 1;
    this->dist_ = d_mid - (d_mid - d_end) * u * u;
  }
}

// Elite's launch tunnel: rectangles rushing out from the centre
void EliteClock::draw_tunnel_(display::Display &it) {
  const Theme &th = THEMES[this->theme_];
  float t = (millis() - this->phase_start_) / (float) TUNNEL_MS;
  it.start_clipping(display::Rect(VIEW_X, VIEW_Y, VIEW_W, VIEW_H));
  const int rings = 8;
  float speed = 1.0f + 2.5f * t;  // speeding up
  for (int i = 0; i < rings; i++) {
    float f = fmodf(t * speed * 1.6f + (float) i / rings, 1.0f);
    int hw = (int) (3.0f + f * f * 200.0f);
    int hh = (int) (hw * 0.55f);
    it.rectangle(SHIP_CX - hw, SHIP_CY - hh, hw * 2, hh * 2, (i % 2) ? th.ship : th.accent);
  }
  it.end_clipping();
}

// Cohen-Sutherland clip to the space view, so huge coordinates (close-up
// docking) don't overflow or waste time drawing off-screen pixels
void EliteClock::line_clipped_(display::Display &it, float x1, float y1, float x2, float y2, Color c) {
  const float xmin = VIEW_X, ymin = VIEW_Y, xmax = VIEW_X + VIEW_W - 1, ymax = VIEW_Y + VIEW_H - 1;
  auto code = [&](float x, float y) {
    int k = 0;
    if (x < xmin)
      k |= 1;
    else if (x > xmax)
      k |= 2;
    if (y < ymin)
      k |= 4;
    else if (y > ymax)
      k |= 8;
    return k;
  };
  int c1 = code(x1, y1), c2 = code(x2, y2);
  for (int guard = 0; guard < 8; guard++) {
    if (!(c1 | c2)) {
      it.line((int) x1, (int) y1, (int) x2, (int) y2, c);
      return;
    }
    if (c1 & c2)
      return;
    int co = c1 ? c1 : c2;
    float x, y;
    if (co & 8) {
      x = x1 + (x2 - x1) * (ymax - y1) / (y2 - y1);
      y = ymax;
    } else if (co & 4) {
      x = x1 + (x2 - x1) * (ymin - y1) / (y2 - y1);
      y = ymin;
    } else if (co & 2) {
      y = y1 + (y2 - y1) * (xmax - x1) / (x2 - x1);
      x = xmax;
    } else {
      y = y1 + (y2 - y1) * (xmin - x1) / (x2 - x1);
      x = xmin;
    }
    if (co == c1) {
      x1 = x;
      y1 = y;
      c1 = code(x1, y1);
    } else {
      x2 = x;
      y2 = y;
      c2 = code(x2, y2);
    }
  }
}

// Sutherland-Hodgman clip a polygon to the space view, then fill it. Faces are convex, so by
// default each scanline is filled from its leftmost to its rightmost crossing. even_odd fills
// between pairs of crossings instead, for concave outlines (the Elite logo's plate).
void EliteClock::fill_poly_clipped_(display::Display &it, const float *xs, const float *ys, int n, Color c,
                                    bool even_odd) {
  float ax[32], ay[32], bx[32], by[32];
  n = std::min(n, 32);
  int na = n;
  for (int i = 0; i < n; i++) {
    ax[i] = xs[i];
    ay[i] = ys[i];
  }
  const float lim[4] = {(float) VIEW_X, (float) (VIEW_X + VIEW_W - 1), (float) VIEW_Y, (float) (VIEW_Y + VIEW_H - 1)};
  for (int edge = 0; edge < 4 && na > 0; edge++) {
    int nb = 0;
    for (int i = 0; i < na && nb < 30; i++) {
      int j = (i + 1) % na;
      float pi = (edge < 2) ? ax[i] : ay[i], pj = (edge < 2) ? ax[j] : ay[j];
      float l = lim[edge];
      bool in_i = (edge % 2 == 0) ? pi >= l : pi <= l;
      bool in_j = (edge % 2 == 0) ? pj >= l : pj <= l;
      if (in_i) {
        bx[nb] = ax[i];
        by[nb++] = ay[i];
      }
      if (in_i != in_j) {
        float k = (l - pi) / (pj - pi);
        bx[nb] = ax[i] + (ax[j] - ax[i]) * k;
        by[nb++] = ay[i] + (ay[j] - ay[i]) * k;
      }
    }
    na = nb;
    memcpy(ax, bx, sizeof(float) * nb);
    memcpy(ay, by, sizeof(float) * nb);
  }
  if (na < 3)
    return;
  // Scanline fill of the clipped polygon. ESPHome's filled_triangle() can
  // hang on degenerate triangles, so we do it ourselves with horizontal spans.
  float fy0 = ay[0], fy1 = ay[0];
  for (int i = 1; i < na; i++) {
    fy0 = std::min(fy0, ay[i]);
    fy1 = std::max(fy1, ay[i]);
  }
  int y0 = (int) ceilf(fy0 - 0.5f), y1 = (int) floorf(fy1 - 0.5f);
  for (int y = y0; y <= y1; y++) {
    float sy = y + 0.5f, xl = 1e9f, xr = -1e9f;
    if (even_odd) {
      float xc[32];
      int nc = 0;
      for (int i = 0; i < na; i++) {
        int j = (i + 1) % na;
        if ((sy < ay[i]) == (sy < ay[j]))
          continue;
        float x = ax[i] + (sy - ay[i]) * (ax[j] - ax[i]) / (ay[j] - ay[i]);
        int k = nc++;
        for (; k > 0 && xc[k - 1] > x; k--)
          xc[k] = xc[k - 1];
        xc[k] = x;
      }
      for (int k = 0; k + 1 < nc; k += 2) {
        int ixl = (int) ceilf(xc[k] - 0.5f), ixr = (int) floorf(xc[k + 1] - 0.5f);
        if (ixr >= ixl)
          it.horizontal_line(ixl, y, ixr - ixl + 1, c);
      }
      continue;
    }
    for (int i = 0; i < na; i++) {
      int j = (i + 1) % na;
      float ya = ay[i], yb = ay[j];
      if ((sy < ya) == (sy < yb))
        continue;  // edge doesn't cross this scanline
      float x = ax[i] + (sy - ya) * (ax[j] - ax[i]) / (yb - ya);
      xl = std::min(xl, x);
      xr = std::max(xr, x);
    }
    int ixl = (int) ceilf(xl - 0.5f), ixr = (int) floorf(xr - 0.5f);
    if (ixr >= ixl)
      it.horizontal_line(ixl, y, ixr - ixl + 1, c);
  }
}

bool EliteClock::get_time_(ESPTime &t) {
  if (this->time_ != nullptr) {
    t = this->time_->now();
    if (t.is_valid())
      return true;
  }
  if (this->fallback_time_ != nullptr) {
    t = this->fallback_time_->now();
    if (t.is_valid())
      return true;
  }
  return false;
}

bool EliteClock::set_theme_by_name(const std::string &name) {
  for (int i = 0; i < NUM_THEMES; i++) {
    if (name == THEMES[i].name) {
      this->theme_ = i;
      return true;
    }
  }
  return false;
}

void EliteClock::show_message(const std::string &msg, float seconds) {
  this->message_ = msg;
  if (this->message_.size() > 38)
    this->message_.resize(38);
  this->message_until_ = millis() + (uint32_t) (seconds * 1000.0f);
}

void EliteClock::prepare_ship_() {
  const ShipBlueprint &s = SHIPS[this->ship_];
  // Faces and edge/face links straight from Elite's data (build_geo_faces_ may replace them)
  this->num_faces_ = s.num_faces < 32 ? s.num_faces : 32;
  for (int f = 0; f < this->num_faces_; f++) {
    this->face_n_[f][0] = s.faces[f].x;
    this->face_n_[f][1] = s.faces[f].y;
    this->face_n_[f][2] = s.faces[f].z;
  }
  for (int i = 0; i < s.num_edges && i < 96; i++) {
    this->edge_f_[i][0] = s.edges[i].f1;
    this->edge_f_[i][1] = s.edges[i].f2;
  }
  // A point on each face: the average of every vertex on an edge bordering it
  int count[32] = {0};
  memset(this->face_pt_, 0, sizeof(this->face_pt_));
  for (int i = 0; i < s.num_edges; i++) {
    const ShipEdge &e = s.edges[i];
    const uint8_t faces[2] = {e.f1, e.f2};
    for (uint8_t f : faces) {
      if (f >= 32)
        continue;
      for (uint8_t vi : {e.v1, e.v2}) {
        this->face_pt_[f][0] += s.verts[vi].x;
        this->face_pt_[f][1] += s.verts[vi].y;
        this->face_pt_[f][2] += s.verts[vi].z;
        count[f]++;
      }
    }
  }
  for (int f = 0; f < 32; f++) {
    if (count[f]) {
      for (int k = 0; k < 3; k++)
        this->face_pt_[f][k] /= count[f];
    }
  }
  this->target_dist_ = s.radius * FOCAL / SHIP_SCREEN_RADIUS;
  if (strcmp(s.name, "Elite Logo") == 0)
    this->target_dist_ /= LOGO_ZOOM;  // bring the lettering closer so it fills the view

  // ---- shaded mode: build an ordered polygon for every face ----
  this->num_loops_ = 0;
  this->logo_plate_ = false;
  if (this->build_logo_faces_() || this->build_geo_faces_()) {
    this->can_shade_ = true;
    return;
  }
  // Ships flagged for borrowed edges can still be shaded if the edges turn out to fit their own
  // faces (the Thargon's do)
  this->can_shade_ = (s.hidden_lines || this->faces_fit_hull_()) && s.num_faces <= MAX_FACES;
  if (!this->can_shade_)
    return;
  auto order_by_angle = [&](uint8_t *idx, int n, int f) {
    // sort the vertices around their centroid, in the plane of face f
    float cx = 0, cy = 0, cz = 0;
    for (int i = 0; i < n; i++) {
      cx += s.verts[idx[i]].x;
      cy += s.verts[idx[i]].y;
      cz += s.verts[idx[i]].z;
    }
    cx /= n;
    cy /= n;
    cz /= n;
    float nx = this->face_n_[f][0], ny = this->face_n_[f][1], nz = this->face_n_[f][2];
    // basis u (any vector perpendicular to n), w = n x u
    float ux, uy, uz;
    if (fabsf(nx) < 0.9f * sqrtf(nx * nx + ny * ny + nz * nz)) {
      ux = 0;
      uy = nz;
      uz = -ny;
    } else {
      ux = -nz;
      uy = 0;
      uz = nx;
    }
    float wx = ny * uz - nz * uy, wy = nz * ux - nx * uz, wz = nx * uy - ny * ux;
    float ang[MAX_POLY * 4];
    for (int i = 0; i < n; i++) {
      float dx = s.verts[idx[i]].x - cx, dy = s.verts[idx[i]].y - cy, dz = s.verts[idx[i]].z - cz;
      ang[i] = atan2f(dx * wx + dy * wy + dz * wz, dx * ux + dy * uy + dz * uz);
    }
    for (int i = 1; i < n; i++)
      for (int j = i; j > 0 && ang[j] < ang[j - 1]; j--) {
        std::swap(ang[j], ang[j - 1]);
        std::swap(idx[j], idx[j - 1]);
      }
  };
  // Vertices on only one edge are antenna/gun tips sticking out of the hull:
  // keep them out of the filled faces (they're still drawn as lines)
  uint8_t degree[64] = {0};
  for (int i = 0; i < s.num_edges; i++) {
    if (s.edges[i].v1 < 64)
      degree[s.edges[i].v1]++;
    if (s.edges[i].v2 < 64)
      degree[s.edges[i].v2]++;
  }
  for (int f = 0; f < s.num_faces; f++) {
    uint8_t n = 0;
    for (int i = 0; i < s.num_edges; i++) {
      const ShipEdge &e = s.edges[i];
      if (e.f1 == e.f2 || (e.f1 != f && e.f2 != f))
        continue;
      for (uint8_t v : {e.v1, e.v2}) {
        if (v >= 64 || degree[v] < 2)
          continue;
        bool have = false;
        for (int k = 0; k < n; k++)
          have |= this->face_poly_[f][k] == v;
        if (!have && n < MAX_POLY)
          this->face_poly_[f][n++] = v;
      }
    }
    if (n >= 3)
      order_by_angle(this->face_poly_[f], n, f);
    this->face_np_[f] = n;
  }
  // closed loops of detail edges (both sides the same face): vents, docking slot
  bool used[96] = {false};
  for (int i = 0; i < s.num_edges && i < 96; i++) {
    const ShipEdge &e = s.edges[i];
    if (used[i] || e.f1 != e.f2 || e.f1 >= s.num_faces || this->num_loops_ >= MAX_LOOPS)
      continue;
    // walk the chain starting at this edge
    uint8_t loop[MAX_POLY];
    int ln = 0, cur_edge = i;
    uint8_t start = e.v1, at = e.v2;
    loop[ln++] = start;
    bool closed = false;
    bool mark[96] = {false};
    mark[i] = true;
    while (ln < MAX_POLY) {
      if (at == start) {
        closed = true;
        break;
      }
      loop[ln++] = at;
      int next = -1, deg = 0;
      for (int j = 0; j < s.num_edges && j < 96; j++) {
        const ShipEdge &g = s.edges[j];
        if (g.f1 != g.f2 || g.f1 != e.f1 || j == cur_edge)
          continue;
        if (g.v1 == at || g.v2 == at) {
          deg++;
          next = j;
        }
      }
      if (deg != 1 || mark[next])
        break;
      mark[next] = true;
      cur_edge = next;
      at = (s.edges[next].v1 == at) ? s.edges[next].v2 : s.edges[next].v1;
    }
    if (closed && ln >= 3) {
      for (int j = 0; j < 96; j++)
        used[j] |= mark[j];
      memcpy(this->loop_v_[this->num_loops_], loop, ln);
      this->loop_n_[this->num_loops_] = ln;
      this->loop_face_[this->num_loops_] = e.f1;
      this->num_loops_++;
    }
  }
  // A face made only of detail edges (e.g. the alloy plate): its loop *is* the face
  for (int l = 0; l < this->num_loops_; l++) {
    int f = this->loop_face_[l];
    if (this->face_np_[f] >= 3)
      continue;
    memcpy(this->face_poly_[f], this->loop_v_[l], this->loop_n_[l]);
    this->face_np_[f] = this->loop_n_[l];
    order_by_angle(this->face_poly_[f], this->face_np_[f], f);
    // drop it from the list of dark recesses
    for (int k = l; k + 1 < this->num_loops_; k++) {
      memcpy(this->loop_v_[k], this->loop_v_[k + 1], MAX_POLY);
      this->loop_n_[k] = this->loop_n_[k + 1];
      this->loop_face_[k] = this->loop_face_[k + 1];
    }
    this->num_loops_--;
    l--;
  }
}

// The Splinter borrows another ship's edge/face links and the Alloy Plate has no real face,
// so Elite's data can't shade them. Both have four vertices, so work their faces out from the
// geometry instead: a tetrahedron for the Splinter, a double-sided quad for the plate.
bool EliteClock::build_geo_faces_() {
  const ShipBlueprint &s = SHIPS[this->ship_];
  if (s.num_verts != 4 || s.num_edges > 96)
    return false;
  bool zero = true;
  for (int f = 0; f < s.num_faces; f++)
    zero &= s.faces[f].x == 0 && s.faces[f].y == 0 && s.faces[f].z == 0;
  if (s.hidden_lines && !zero)
    return false;  // Elite's own faces are fine
  float v[4][3];
  for (int i = 0; i < 4; i++) {
    v[i][0] = s.verts[i].x;
    v[i][1] = s.verts[i].y;
    v[i][2] = s.verts[i].z;
  }
  auto cross = [](const float *o, const float *a, const float *b, float *n) {
    float ax = a[0] - o[0], ay = a[1] - o[1], az = a[2] - o[2];
    float bx = b[0] - o[0], by = b[1] - o[1], bz = b[2] - o[2];
    n[0] = ay * bz - az * by;
    n[1] = az * bx - ax * bz;
    n[2] = ax * by - ay * bx;
  };
  float n[3];
  cross(v[0], v[1], v[2], n);
  float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  if (len < 1e-3f)
    return false;
  float off = ((v[3][0] - v[0][0]) * n[0] + (v[3][1] - v[0][1]) * n[1] + (v[3][2] - v[0][2]) * n[2]) / len;

  if (fabsf(off) < 2.0f) {
    // Flat (the Alloy Plate): one polygon, following the edges, as a front and a back face
    uint8_t poly[4];
    bool seen[4] = {true, false, false, false};
    poly[0] = 0;
    for (int k = 1; k < 4; k++) {
      int next = -1;
      for (int i = 0; i < s.num_edges && next < 0; i++) {
        const ShipEdge &e = s.edges[i];
        if (e.v1 == poly[k - 1] && e.v2 < 4 && !seen[e.v2])
          next = e.v2;
        else if (e.v2 == poly[k - 1] && e.v1 < 4 && !seen[e.v1])
          next = e.v1;
      }
      if (next < 0)
        return false;
      poly[k] = next;
      seen[next] = true;
    }
    // Newell's method for the normal of the (nearly) planar quad
    float nn[3] = {0, 0, 0};
    for (int k = 0; k < 4; k++) {
      const float *a = v[poly[k]], *b = v[poly[(k + 1) & 3]];
      nn[0] += (a[1] - b[1]) * (a[2] + b[2]);
      nn[1] += (a[2] - b[2]) * (a[0] + b[0]);
      nn[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    for (int f = 0; f < 2; f++) {
      float sign = f ? -1.0f : 1.0f;
      for (int k = 0; k < 3; k++) {
        this->face_n_[f][k] = nn[k] * sign;
        this->face_pt_[f][k] = (v[0][k] + v[1][k] + v[2][k] + v[3][k]) * 0.25f;
      }
      for (int k = 0; k < 4; k++)
        this->face_poly_[f][k] = poly[f ? 3 - k : k];
      this->face_np_[f] = 4;
    }
    this->num_faces_ = 2;
    for (int i = 0; i < s.num_edges; i++) {
      this->edge_f_[i][0] = 0;
      this->edge_f_[i][1] = 1;
    }
    return true;
  }

  // Tetrahedron (the Splinter): face k is the triangle opposite vertex k
  for (int k = 0; k < 4; k++) {
    uint8_t *p = this->face_poly_[k];
    int m = 0;
    for (int i = 0; i < 4; i++)
      if (i != k)
        p[m++] = i;
    this->face_np_[k] = 3;
    float fn[3];
    cross(v[p[0]], v[p[1]], v[p[2]], fn);
    float d = 0;
    for (int j = 0; j < 3; j++) {
      this->face_pt_[k][j] = (v[p[0]][j] + v[p[1]][j] + v[p[2]][j]) / 3.0f;
      d += fn[j] * (v[k][j] - this->face_pt_[k][j]);
    }
    float sign = d > 0 ? -1.0f : 1.0f;  // point away from the opposite vertex
    for (int j = 0; j < 3; j++)
      this->face_n_[k][j] = fn[j] * sign;
  }
  this->num_faces_ = 4;
  // an edge a-b lies on the two faces opposite the other two vertices
  for (int i = 0; i < s.num_edges; i++) {
    const ShipEdge &e = s.edges[i];
    int m = 0;
    for (int k = 0; k < 4 && m < 2; k++)
      if (k != e.v1 && k != e.v2)
        this->edge_f_[i][m++] = k;
  }
  return true;
}

// The Elite logo is a flat, zero-thickness plate (the outline, all at y = -9) with an open box
// standing on it, whose top carries the lettering. Elite only gives the plate an upward face and
// files the outline as detail lines, so from below it vanished and in shaded mode the outline came
// out as a black hole. Rebuild it as: plate top and bottom (faces 0/1, drawn before or after the
// box, see draw_ship_), then the box's top, front, back, left and right.
bool EliteClock::build_logo_faces_() {
  const ShipBlueprint &s = SHIPS[this->ship_];
  if (strcmp(s.name, "Elite Logo") != 0 || s.num_verts != 42)
    return false;
  static const uint8_t PLATE[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
  // box base 4, 12, 13, 8 (on the plate) and top 14, 15, 16, 17
  static const uint8_t BOX[5][4] = {
      {14, 15, 16, 17},  // 2 top
      {4, 8, 17, 14},    // 3 front
      {12, 13, 16, 15},  // 4 back
      {4, 12, 15, 14},   // 5 left
      {8, 13, 16, 17},   // 6 right
  };
  const float bc[3] = {0, 1, -10};  // middle of the box
  for (int f = 0; f < 2; f++) {
    memcpy(this->face_poly_[f], PLATE, 12);
    if (f)
      std::reverse(this->face_poly_[f], this->face_poly_[f] + 12);
    this->face_np_[f] = 12;
    this->face_n_[f][0] = 0;
    this->face_n_[f][1] = f ? -1 : 1;
    this->face_n_[f][2] = 0;
    this->face_pt_[f][0] = 0;
    this->face_pt_[f][1] = s.verts[0].y;
    this->face_pt_[f][2] = 0;
  }
  for (int b = 0; b < 5; b++) {
    int f = b + 2;
    memcpy(this->face_poly_[f], BOX[b], 4);
    this->face_np_[f] = 4;
    float nn[3] = {0, 0, 0}, c[3] = {0, 0, 0};
    for (int k = 0; k < 4; k++) {
      const ShipVertex &a = s.verts[BOX[b][k]], &v = s.verts[BOX[b][(k + 1) & 3]];
      nn[0] += (a.y - v.y) * (a.z + v.z);
      nn[1] += (a.z - v.z) * (a.x + v.x);
      nn[2] += (a.x - v.x) * (a.y + v.y);
      c[0] += a.x * 0.25f;
      c[1] += a.y * 0.25f;
      c[2] += a.z * 0.25f;
    }
    float out = nn[0] * (c[0] - bc[0]) + nn[1] * (c[1] - bc[1]) + nn[2] * (c[2] - bc[2]);
    for (int k = 0; k < 3; k++) {
      this->face_n_[f][k] = out < 0 ? -nn[k] : nn[k];
      this->face_pt_[f][k] = c[k];
    }
  }
  this->num_faces_ = 7;
  // which faces each edge borders; letters (detail lines) sit on the box top
  for (int i = 0; i < s.num_edges && i < 96; i++) {
    const ShipEdge &e = s.edges[i];
    uint8_t f1 = 2, f2 = 2;
    if (e.v1 < 12 && e.v2 < 12 && !((e.v1 == 4 && e.v2 == 8) || (e.v1 == 8 && e.v2 == 4))) {
      f1 = 0;  // the plate outline
      f2 = 1;
    } else if (e.v1 <= 17 && e.v2 <= 17) {
      // a box edge: the two box faces that hold both its ends (or a box face and the plate top)
      int m = 0;
      uint8_t ff[2] = {0, 0};
      for (int b = 0; b < 5 && m < 2; b++) {
        bool h1 = false, h2 = false;
        for (int k = 0; k < 4; k++) {
          h1 |= BOX[b][k] == e.v1;
          h2 |= BOX[b][k] == e.v2;
        }
        if (h1 && h2)
          ff[m++] = b + 2;
      }
      f1 = ff[0];
      f2 = m == 2 ? ff[1] : 0;
    }
    this->edge_f_[i][0] = f1;
    this->edge_f_[i][1] = f2;
  }
  this->logo_plate_ = true;
  return true;
}

// True when every face's normal points out of the ship and no vertex sits clearly in front of any
// face plane, i.e. the edge/face links describe a convex hull that back-face culling can trust.
bool EliteClock::faces_fit_hull_() const {
  const ShipBlueprint &s = SHIPS[this->ship_];
  if (s.num_faces == 0 || s.num_faces > 32)
    return false;
  float cx = 0, cy = 0, cz = 0;
  for (int i = 0; i < s.num_verts; i++) {
    cx += s.verts[i].x;
    cy += s.verts[i].y;
    cz += s.verts[i].z;
  }
  cx /= s.num_verts;
  cy /= s.num_verts;
  cz /= s.num_verts;
  const float tol = 0.1f * s.radius;  // Elite's normals are rounded
  for (int f = 0; f < s.num_faces; f++) {
    const float *n = this->face_n_[f], *p = this->face_pt_[f];
    float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len < 1e-3f)
      return false;
    if (n[0] * (p[0] - cx) + n[1] * (p[1] - cy) + n[2] * (p[2] - cz) <= 0)
      return false;  // normal points inwards: the edges belong to another ship
    for (int i = 0; i < s.num_verts; i++) {
      float d = (n[0] * (s.verts[i].x - p[0]) + n[1] * (s.verts[i].y - p[1]) + n[2] * (s.verts[i].z - p[2])) / len;
      if (d > tol)
        return false;
    }
  }
  return true;
}

void EliteClock::update_motion_(float dt) {
  if (this->phase_ == PHASE_DOCK || this->game_ != GAME_OFF)
    return;  // the docking sequence / minigame drives the attitude and distance
  // Tumble at this ship's (random) rates
  float k = this->rot_speed_ / 5.0f;
  mat_rotate(this->m_, 0, this->tumble_[0] * k * dt);
  mat_rotate(this->m_, 2, this->tumble_[2] * k * dt);
  mat_rotate(this->m_, 1, this->tumble_[1] * k * dt);
  if ((++this->frame_count_ & 31) == 0)
    mat_orthonormalise(this->m_);

  // Fly-in from the distance, easing out (time based, so slow frames don't stall it)
  if (this->fly_t_ < 1.0f) {
    this->fly_t_ = (millis() - this->fly_start_) / (FLY_IN_SECONDS * 1000.0f);
    if (this->fly_t_ > 1.0f)
      this->fly_t_ = 1.0f;
  }
  float u = 1.0f - this->fly_t_;
  float ease = u * u * u;
  this->dist_ = this->target_dist_ * (1.0f + 14.0f * ease);
}

void EliteClock::draw_stars_(display::Display &it, float dt, float boost) {
  const Theme &th = THEMES[this->theme_];
  const float speed = 0.06f * dt * boost;  // gentle forward drift (fast in hyperspace)
  for (auto &s : this->stars_) {
    float oz = s.z;
    s.z -= speed;
    int sx = SHIP_CX + (int) (s.x / s.z * 60.0f);
    int sy = SHIP_CY + (int) (s.y / s.z * 60.0f);
    if (s.z <= 0.04f || sx < VIEW_X || sx >= VIEW_X + VIEW_W || sy < VIEW_Y || sy >= VIEW_Y + VIEW_H) {
      s.x = frand() * 2.0f - 1.0f;
      s.y = frand() * 2.0f - 1.0f;
      s.z = 0.6f + frand() * 0.4f;
      continue;
    }
    if (boost > 2.0f) {
      // streak from where the star was last frame
      int ox = SHIP_CX + (int) (s.x / oz * 60.0f), oy = SHIP_CY + (int) (s.y / oz * 60.0f);
      it.start_clipping(display::Rect(VIEW_X, VIEW_Y, VIEW_W, VIEW_H));
      it.line(ox, oy, sx, sy, th.stars);
      it.end_clipping();
    } else if (s.z < 0.25f)
      it.filled_rectangle(sx, sy, 2, 2, th.stars);
    else
      it.draw_pixel_at(sx, sy, th.stars);
  }
}

void EliteClock::draw_ship_(display::Display &it) {
  const ShipBlueprint &s = SHIPS[this->ship_];
  const Theme &th = THEMES[this->theme_];
  static float px[64], py[64], pz[64];
  static bool ok[64];

  // Transform and project the vertices
  for (int i = 0; i < s.num_verts && i < 64; i++) {
    float v[3];
    mat_apply(this->m_, s.verts[i].x, s.verts[i].y, s.verts[i].z, v);
    v[0] += this->view_off_[0];
    v[1] += this->view_off_[1];
    float z = v[2] + this->dist_;
    pz[i] = z;
    ok[i] = z > 1.0f;
    if (ok[i]) {
      px[i] = SHIP_CX + v[0] * FOCAL / z;
      py[i] = SHIP_CY - v[1] * FOCAL / z;
    }
  }

  const bool shaded = this->render_mode_ != RENDER_WIREFRAME && this->can_shade_;
  const Color sc = this->ship_col_();

  // Back-face culling (Elite-style hidden line removal)
  uint32_t visible = 0xFFFFFFFF;
  float depth[32];
  float shade[32];
  bool cull = (this->hidden_lines_ && s.hidden_lines) || shaded;
  const int nf = this->num_faces_;
  if (cull) {
    visible = 0;
    // light from the upper left, slightly towards the viewer
    const float lx = -0.45f, ly = 0.55f, lz = -0.70f;
    for (int f = 0; f < nf; f++) {
      float n[3], p[3];
      mat_apply(this->m_, this->face_n_[f][0], this->face_n_[f][1], this->face_n_[f][2], n);
      mat_apply(this->m_, this->face_pt_[f][0], this->face_pt_[f][1], this->face_pt_[f][2], p);
      p[0] += this->view_off_[0];
      p[1] += this->view_off_[1];
      p[2] += this->dist_;
      depth[f] = p[2];
      // visible if the normal points back towards the camera at the origin
      if (n[0] * -p[0] + n[1] * -p[1] + n[2] * -p[2] > 0.0f)
        visible |= (1UL << f);
      float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-6f;
      float d = (n[0] * lx + n[1] * ly + n[2] * lz) / nl;
      shade[f] = 0.30f + 0.70f * (d > 0 ? d : 0);
    }
  }

  if (shaded) {
    // painter's algorithm: furthest visible faces first
    uint8_t order[MAX_FACES];
    int nvis = 0;
    for (int f = 0; f < nf && f < MAX_FACES; f++)
      if ((visible >> f) & 1)
        order[nvis++] = f;
    for (int i = 1; i < nvis; i++)
      for (int j = i; j > 0 && depth[order[j]] > depth[order[j - 1]]; j--)
        std::swap(order[j], order[j - 1]);
    if (this->logo_plate_) {
      // the box stands on the plate: plate top first, plate bottom (covering the box) last
      int k = 0;
      uint8_t sorted[MAX_FACES];
      for (int i = 0; i < nvis; i++)
        if (order[i] == 0)
          sorted[k++] = 0;
      for (int i = 0; i < nvis; i++)
        if (order[i] > 1)
          sorted[k++] = order[i];
      for (int i = 0; i < nvis; i++)
        if (order[i] == 1)
          sorted[k++] = 1;
      memcpy(order, sorted, nvis);
    }
    for (int oi = 0; oi < nvis; oi++) {
      int f = order[oi];
      int n = this->face_np_[f];
      if (n < 3)
        continue;
      float xs[MAX_POLY], ys[MAX_POLY];
      bool all_ok = true;
      for (int k = 0; k < n; k++) {
        uint8_t v = this->face_poly_[f][k];
        all_ok &= ok[v];
        xs[k] = px[v];
        ys[k] = py[v];
      }
      if (!all_ok)
        continue;
      float sh = shade[f];
      Color col((uint8_t) (sc.r * sh), (uint8_t) (sc.g * sh), (uint8_t) (sc.b * sh));
      this->fill_poly_clipped_(it, xs, ys, n, col, this->logo_plate_ && f < 2);
      // dark recesses: vents and docking slots on this face
      for (int l = 0; l < this->num_loops_; l++) {
        if (this->loop_face_[l] != f)
          continue;
        float lxs[MAX_POLY], lys[MAX_POLY];
        bool lok = true;
        for (int k = 0; k < this->loop_n_[l]; k++) {
          uint8_t v = this->loop_v_[l][k];
          lok &= ok[v];
          lxs[k] = px[v];
          lys[k] = py[v];
        }
        if (lok)
          this->fill_poly_clipped_(it, lxs, lys, this->loop_n_[l], Color(0, 0, 0));
      }
    }
  }

  // Edges: all visible ones in wireframe / shaded+edges; just the detail lines in plain shaded
  for (int i = 0; i < s.num_edges; i++) {
    const ShipEdge &e = s.edges[i];
    if (e.v1 >= 64 || e.v2 >= 64 || !ok[e.v1] || !ok[e.v2])
      continue;
    const uint8_t f1 = this->edge_f_[i][0], f2 = this->edge_f_[i][1];
    if (cull) {
      bool v1 = f1 >= nf || (visible >> f1) & 1;
      bool v2 = f2 >= nf || (visible >> f2) & 1;
      if (!v1 && !v2)
        continue;
      // seen from below, the logo's plate hides the box standing on it
      if (this->logo_plate_ && (visible & 2) && f1 > 1 && f2 > 1)
        continue;
    }
    if (shaded && this->render_mode_ == RENDER_SHADED && f1 != f2)
      continue;
    this->line_clipped_(it, px[e.v1], py[e.v1], px[e.v2], py[e.v2], sc);
  }
}

void EliteClock::draw_text_(display::Display &it, int x, int y, const char *s, int scale, Color c, bool clock_font) {
  // The selectable font is only used for the big clock digits; small text stays in the
  // BBC Micro font, which is far easier to read at 8 px
  const uint8_t *font = (clock_font && this->exec_font_) ? FONT_EXEC : FONT_BBC;
  for (; *s; s++, x += 8 * scale) {
    uint8_t ch = (uint8_t) *s;
    if (ch < 32 || ch > 127)
      ch = '?';
    if (ch == ' ')
      continue;
    const uint8_t *g = font + (ch - 32) * 8;
    for (int row = 0; row < 8; row++) {
      uint8_t bits = g[row];
      int col = 0;
      while (col < 8) {
        if (!(bits & (0x80 >> col))) {
          col++;
          continue;
        }
        int start = col;
        while (col < 8 && (bits & (0x80 >> col)))
          col++;
        // draw a horizontal run of lit pixels in one go
        if (scale == 1 && col - start == 1)
          it.draw_pixel_at(x + start, y + row, c);
        else
          it.filled_rectangle(x + start * scale, y + row * scale, (col - start) * scale, scale, c);
      }
    }
  }
}

void EliteClock::draw_text_centered_(display::Display &it, int cx, int y, const char *s, int scale, Color c,
                                     bool clock_font) {
  this->draw_text_(it, cx - (int) strlen(s) * 4 * scale, y, s, scale, c, clock_font);
}

void EliteClock::draw_text_right_(display::Display &it, int rx, int y, const char *s, int scale, Color c) {
  this->draw_text_(it, rx - (int) strlen(s) * 8 * scale, y, s, scale, c);
}

void EliteClock::info_line_(char *buf, size_t len) {
  const ShipBlueprint &s = SHIPS[this->ship_];
  // Rotate through the ship's stats every 4 seconds
  switch ((millis() / 4000) % 4) {
    case 0:
      snprintf(buf, len, "Bounty %u.%uCr", s.bounty / 10, s.bounty % 10);
      break;
    case 1:
      snprintf(buf, len, "Speed %u.%02uLM", s.speed / 100, s.speed % 100);
      break;
    case 2:
      snprintf(buf, len, "Energy %u", s.energy);
      break;
    default:
      if (s.laser == 0 && s.missiles == 0)
        snprintf(buf, len, "Unarmed");
      else if (s.laser == 0)
        snprintf(buf, len, "Missiles %u", s.missiles);
      else
        snprintf(buf, len, "%s Laser M:%u", laser_name(s.laser), s.missiles);
      break;
  }
}

void EliteClock::draw(display::Display &it) {
  const Theme &th = THEMES[this->theme_];
  uint32_t now_ms = millis();
  float dt = (now_ms - this->last_frame_) / 1000.0f;
  if (dt > 0.25f)
    dt = 0.25f;
  this->last_frame_ = now_ms;
  this->fps_frames_++;
  if (now_ms - this->fps_t0_ >= 10000) {
    ESP_LOGD(TAG, "%.1f fps", this->fps_frames_ * 1000.0f / (now_ms - this->fps_t0_));
    this->fps_frames_ = 0;
    this->fps_t0_ = now_ms;
  }

  it.fill(Color::BLACK);
  if (this->game_ != GAME_OFF) {
    this->update_game_(dt);
    if (this->game_ != GAME_OFF) {
      this->draw_game_view_(it, dt);
      it.rectangle(0, 0, SCREEN_W, SCREEN_H, th.frame);
      it.horizontal_line(0, DIVIDER_Y, SCREEN_W, th.frame);
      this->draw_game_hud_(it);
      return;
    }
  }
  this->update_motion_(dt);
  this->update_contacts_(dt);

  // ---- space view ----
  this->update_phase_();
  if (this->starfield_) {
    float boost = 1.0f;
    if (this->phase_ == PHASE_HYPERSPACE)
      boost = 30.0f;
    else if (this->phase_ == PHASE_TUNNEL)
      boost = 6.0f + 40.0f * (millis() - this->phase_start_) / (float) TUNNEL_MS;  // speeding up
    else if (this->phase_ == PHASE_DOCK)
      boost = 1.0f + 5.0f * (millis() - this->phase_start_) / (float) DOCK_MS;
    this->draw_stars_(it, dt, boost);
  }
  if (this->phase_ == PHASE_EXPLODE)
    this->draw_explosion_(it);
  else if (this->phase_ == PHASE_HYPERSPACE)
    this->draw_hyperspace_(it);
  else if (this->phase_ == PHASE_TUNNEL)
    this->draw_tunnel_(it);
  else
    this->draw_ship_(it);
  if (this->phase_ == PHASE_LASER)
    this->draw_lasers_(it);

  // header: Commander name, or the classic title if blank
  char buf[48];
  if (this->commander_.empty()) {
    snprintf(buf, sizeof(buf), "---- E L I T E ----");
  } else {
    snprintf(buf, sizeof(buf), "Commander %.28s", this->commander_.c_str());
  }
  this->draw_text_centered_(it, SCREEN_W / 2, 5, buf, 1, th.text);

  // ship name at the bottom of the space view
  // IP address for 30 s after it is first known, just above the stats line;
  // the ship name moves up a line while it's showing
  // With the scanner on, the cycling ship stats take that spot once the IP has gone
  int name_y = DIVIDER_Y - 13;
  if (!this->ip_.empty() && millis() - this->ip_t0_ < IP_SHOW_MS) {
    snprintf(buf, sizeof(buf), "IP %s", this->ip_.c_str());
    this->draw_text_right_(it, SCREEN_W - 6, DIVIDER_Y - 11, buf, 1, th.text);
    name_y = DIVIDER_Y - 24;
  } else if (this->scanner_ && this->show_info_ && (this->phase_ == PHASE_SHOW || this->phase_ == PHASE_LASER)) {
    this->info_line_(buf, sizeof(buf));
    this->draw_text_right_(it, SCREEN_W - 6, DIVIDER_Y - 11, buf, 1, th.accent);
    name_y = DIVIDER_Y - 24;
  }
  if (this->phase_ == PHASE_HYPERSPACE)
    this->draw_text_centered_(it, SCREEN_W / 2, name_y, "Hyperspace", 1, th.accent);
  else if (this->phase_ == PHASE_DOCK)
    this->draw_text_centered_(it, SCREEN_W / 2, name_y, "Docking", 1, th.accent);
  else if (this->phase_ == PHASE_TUNNEL)
    this->draw_text_centered_(it, SCREEN_W / 2, name_y, "Launching", 1, th.accent);
  else if (this->target_ >= 0) {
    snprintf(buf, sizeof(buf), "Target: %s", SHIPS[this->contacts_[this->target_].ship].name);
    this->draw_text_centered_(it, SCREEN_W / 2, name_y, buf, 1, th.accent);
  } else if (this->phase_ == PHASE_SHOW || this->phase_ == PHASE_LASER)
    this->draw_text_centered_(it, SCREEN_W / 2, name_y, SHIPS[this->ship_].name, 1, th.accent);

  // flashing in-flight message
  if (!this->message_.empty()) {
    if ((int32_t) (this->message_until_ - now_ms) <= 0) {
      this->message_.clear();
    } else if ((now_ms / 500) % 2 == 0) {
      this->draw_text_centered_(it, SCREEN_W / 2, name_y - 17, this->message_.c_str(), 1, th.accent);
    }
  }

  // ---- frame ----
  it.rectangle(0, 0, SCREEN_W, SCREEN_H, th.frame);
  it.horizontal_line(0, DIVIDER_Y, SCREEN_W, th.frame);

  // ---- clock (or the scanner, with a small clock beside it) ----
  ESPTime t;
  bool valid = this->get_time_(t);
  if (this->scanner_) {
    this->draw_scanner_(it, th, valid, t);
    return;
  }
  const int scale = 5;  // 40 px tall digits
  const int clock_y = DIVIDER_Y + 6;
  if (valid) {
    int hour = t.hour;
    const char *ampm = nullptr;
    if (!this->use_24h_) {
      ampm = hour < 12 ? "AM" : "PM";
      hour = hour % 12;
      if (hour == 0)
        hour = 12;
    }
    bool colon = (t.second % 2) == 0;
    if (this->use_24h_)
      snprintf(buf, sizeof(buf), "%02d%c%02d", hour, colon ? ':' : ' ', t.minute);
    else
      snprintf(buf, sizeof(buf), "%d%c%02d", hour, colon ? ':' : ' ', t.minute);
    int w = (int) strlen(buf) * 8 * scale;
    int ampm_w = ampm != nullptr ? 2 * 8 * 2 + 6 : 0;
    int x = (SCREEN_W - w - ampm_w) / 2;
    this->draw_text_(it, x, clock_y, buf, scale, th.text, true);
    if (ampm != nullptr)
      this->draw_text_(it, x + w + 6, clock_y + 8 * scale - 16, ampm, 2, th.text, true);
  } else {
    this->draw_text_centered_(it, SCREEN_W / 2, clock_y, "--:--", scale, th.text, true);
  }

  // bottom line: date on the left, ship stats on the right
  const int bottom_y = SCREEN_H - 11;
  if (this->show_date_ && valid) {
    size_t n = t.strftime(buf, sizeof(buf), "%a %d %b");
    buf[n] = 0;
    this->draw_text_(it, 6, bottom_y, buf, 1, th.text);
  }
  if (this->show_info_) {
    this->info_line_(buf, sizeof(buf));
    this->draw_text_right_(it, SCREEN_W - 6, bottom_y, buf, 1, th.accent);
  }
}

// ---------------------------------------------------------------------------
// Radar scanner: an ellipse in the clock panel. Each blip sits on a stalk that
// shows how far above or below us it is. Contact 0 is the ship on view, dead
// ahead; the others drift slowly around us.
// ---------------------------------------------------------------------------
void EliteClock::init_contacts_() {
  for (int k = 0; k < NUM_CONTACTS; k++) {
    Contact &c = this->contacts_[k];
    c.ship = this->ship_;
    if (k > 0) {
      // a different ship from everything else on the scanner (not the logo)
      for (int tries = 0; tries < 50; tries++) {
        c.ship = random_uint32() % NUM_SHIPS;
        bool clash = c.ship == this->ship_ || strcmp(SHIPS[c.ship].name, "Elite Logo") == 0;
        for (int j = 1; j < k; j++)
          clash |= this->contacts_[j].ship == c.ship;
        if (!clash)
          break;
      }
    }
    // spread the others around the compass, at a range of distances
    c.ang = 6.2832f * k / (NUM_CONTACTS - 1) + (frand() - 0.5f) * 0.9f;
    c.rad = 0.4f + frand() * 0.5f;
    c.w = (0.03f + frand() * 0.06f) * (frand() < 0.5f ? -1.0f : 1.0f);
    c.hp = frand() * 6.2832f;
    c.hw = 0.2f + frand() * 0.4f;
    c.hamp = 0.3f + frand() * 0.7f;
    c.col = random_uint32() % NUM_RANDOM_COLOURS;
  }
}

void EliteClock::update_contacts_(float dt) {
  this->scan_t_ += dt;
  for (int k = 1; k < NUM_CONTACTS; k++) {
    Contact &c = this->contacts_[k];
    c.ang += c.w * dt;
    c.hp += c.hw * dt;
    if (c.ang > 6.2832f)
      c.ang -= 6.2832f;
    if (c.ang < 0)
      c.ang += 6.2832f;
    if (c.hp > 6.2832f)
      c.hp -= 6.2832f;
  }
}

// Screen position of a contact: (px, py) on the scanner plane, ty the top of its stalk
void EliteClock::contact_screen_(int k, int &px, int &py, int &ty) const {
  float x, z, h;
  if (k == 0) {
    x = 0.0f;
    z = 0.55f;
    h = 0.35f + 0.1f * sinf(this->scan_t_ * 0.8f);
  } else {
    const Contact &c = this->contacts_[k];
    float r = c.rad * (1.0f + 0.08f * sinf(c.hp * 0.7f));
    x = r * cosf(c.ang);
    z = r * sinf(c.ang);
    h = c.hamp * sinf(c.hp);
  }
  px = SCAN_CX + (int) lroundf(x * SCAN_RX);
  py = SCAN_CY - (int) lroundf(z * SCAN_RY);
  ty = py - (int) lroundf(h * SCAN_STALK);
  if (ty < DIVIDER_Y + 3)
    ty = DIVIDER_Y + 3;
  if (ty > SCREEN_H - 4)
    ty = SCREEN_H - 4;
}

// The contact (1..) nearest a tap, or -1. Generous, as the touch panel isn't precise.
int EliteClock::pick_contact_(int x, int y) const {
  int best = -1, best_d = 18 * 18;
  for (int k = 1; k < NUM_CONTACTS; k++) {
    int px, py, ty;
    this->contact_screen_(k, px, py, ty);
    int lo = std::min(py, ty), hi = std::max(py, ty);
    int ny = y < lo ? lo : (y > hi ? hi : y);  // nearest point on the stalk
    int d = (x - px) * (x - px) + (y - ny) * (y - ny);
    if (d < best_d) {
      best_d = d;
      best = k;
    }
  }
  return best;
}

void EliteClock::draw_scanner_(display::Display &it, const Theme &th, bool valid, ESPTime &t) {
  char buf[24];
  // small clock and date on the left
  const int y0 = DIVIDER_Y + 8;
  if (valid) {
    int hour = t.hour;
    const char *ampm = nullptr;
    if (!this->use_24h_) {
      ampm = hour < 12 ? "AM" : "PM";
      hour = hour % 12;
      if (hour == 0)
        hour = 12;
    }
    char colon = (t.second % 2) == 0 ? ':' : ' ';
    if (this->use_24h_)
      snprintf(buf, sizeof(buf), "%02d%c%02d", hour, colon, t.minute);
    else
      snprintf(buf, sizeof(buf), "%d%c%02d", hour, colon, t.minute);
    this->draw_text_(it, 6, y0, buf, 2, th.text, true);
    if (ampm != nullptr)
      this->draw_text_(it, 6 + (int) strlen(buf) * 16 + 2, y0 + 8, ampm, 1, th.text);
    if (this->show_date_) {
      size_t n = t.strftime(buf, sizeof(buf), "%a");
      buf[n] = 0;
      this->draw_text_(it, 6, y0 + 22, buf, 1, th.text);
      n = t.strftime(buf, sizeof(buf), "%d %b");
      buf[n] = 0;
      this->draw_text_(it, 6, y0 + 34, buf, 1, th.text);
    }
  } else {
    this->draw_text_(it, 6, y0, "--:--", 2, th.text, true);
  }

  // the scanner: outer and inner range rings, cross-hairs and the field of view
  const Color dim(th.frame.r / 2, th.frame.g / 2, th.frame.b / 2);
  const int SEG = 48;
  int ox = SCAN_CX + SCAN_RX, oy = SCAN_CY, ix = SCAN_CX + SCAN_RX / 2, iy = SCAN_CY;
  for (int i = 1; i <= SEG; i++) {
    float a = 6.2832f * i / SEG;
    float ca = cosf(a), sa = sinf(a);
    int nx = SCAN_CX + (int) lroundf(ca * SCAN_RX), ny = SCAN_CY - (int) lroundf(sa * SCAN_RY);
    int mx = SCAN_CX + (int) lroundf(ca * SCAN_RX * 0.5f), my = SCAN_CY - (int) lroundf(sa * SCAN_RY * 0.5f);
    it.line(ix, iy, mx, my, dim);
    it.line(ox, oy, nx, ny, th.frame);
    ox = nx;
    oy = ny;
    ix = mx;
    iy = my;
  }
  it.horizontal_line(SCAN_CX - SCAN_RX, SCAN_CY, 2 * SCAN_RX, dim);
  it.vertical_line(SCAN_CX, SCAN_CY - SCAN_RY, 2 * SCAN_RY, dim);
  int vx = (int) lroundf(SCAN_RX * 0.5f), vy = (int) lroundf(SCAN_RY * 0.866f);
  it.line(SCAN_CX, SCAN_CY, SCAN_CX - vx, SCAN_CY - vy, dim);
  it.line(SCAN_CX, SCAN_CY, SCAN_CX + vx, SCAN_CY - vy, dim);
  // our own ship in the middle
  it.line(SCAN_CX, SCAN_CY - 2, SCAN_CX - 3, SCAN_CY + 2, th.text);
  it.line(SCAN_CX, SCAN_CY - 2, SCAN_CX + 3, SCAN_CY + 2, th.text);
  it.horizontal_line(SCAN_CX - 3, SCAN_CY + 2, 7, th.text);

  // blips, the ones furthest away first
  int order[NUM_CONTACTS], pys[NUM_CONTACTS];
  for (int k = 0; k < NUM_CONTACTS; k++) {
    int px, ty;
    this->contact_screen_(k, px, pys[k], ty);
    order[k] = k;
  }
  for (int i = 1; i < NUM_CONTACTS; i++)
    for (int j = i; j > 0 && pys[order[j]] < pys[order[j - 1]]; j--)
      std::swap(order[j], order[j - 1]);
  bool showing = this->phase_ == PHASE_SHOW || this->phase_ == PHASE_LASER;
  for (int i = 0; i < NUM_CONTACTS; i++) {
    int k = order[i];
    if (k == 0 && !showing)
      continue;  // the ship on view is exploding or we're in hyperspace
    int px, py, ty;
    this->contact_screen_(k, px, py, ty);
    int ship = k == 0 ? this->ship_ : this->contacts_[k].ship;
    Color c = k == 0 ? this->ship_col_() : RANDOM_COLOURS[this->contacts_[k].col];
    it.vertical_line(px, std::min(py, ty), abs(py - ty) + 1, c);
    int w = this->is_station_(ship) ? 3 : 2;
    it.filled_rectangle(px - w, ty - 1, 2 * w + 1, 3, c);
    if (k == this->target_ && ((millis() / 150) % 2 == 0))
      it.rectangle(px - 6, ty - 5, 13, 11, th.text);
  }
}

// ---------------------------------------------------------------------------
// Touch: tap = next ship, swipe left/right = next/previous, swipe up = docking
//        game, long press = toggle ship info, any touch dismisses a message
// ---------------------------------------------------------------------------
void EliteClock::touch_start(int x, int y) {
  this->touching_ = true;
  this->long_fired_ = false;
  this->touch_x0_ = this->touch_x_ = x;
  this->touch_y0_ = this->touch_y_ = y;
  this->touch_t0_ = millis();
}

void EliteClock::touch_move(int x, int y) {
  this->touch_x_ = x;
  this->touch_y_ = y;
}

void EliteClock::touch_end() {
  if (!this->touching_)
    return;
  this->touching_ = false;
  if (this->game_ != GAME_OFF) {
    // in the game, touches steer and thrust; a tap on the result screen leaves it
    if (this->game_ == GAME_OVER && millis() - this->game_t0_ > 1000)
      this->stop_dock_game();
    return;
  }
  if (this->long_fired_)
    return;
  if (!this->message_.empty()) {
    this->message_.clear();
    return;
  }
  int dx = this->touch_x_ - this->touch_x0_;
  int dy = this->touch_y_ - this->touch_y0_;
  bool tap = dx * dx + dy * dy < 25 * 25;
  // Tap the clock panel: turn the scanner on. With it on, tap a blip to fly that
  // ship in, or tap anywhere else down there to go back to the big clock.
  if (tap && this->touch_y0_ > DIVIDER_Y) {
    if (!this->scanner_) {
      this->scanner_ = true;
    } else {
      int k = this->pick_contact_(this->touch_x0_, this->touch_y0_);
      if (k > 0) {
        if (this->phase_ == PHASE_SHOW && this->target_ < 0) {
          this->target_ = k;
          this->target_t0_ = millis();
        }
      } else {
        this->scanner_ = false;
        this->target_ = -1;
      }
    }
    ESP_LOGD(TAG, "Scanner %s", this->scanner_ ? "on" : "off");
    return;
  }
  if (this->phase_ != PHASE_SHOW)
    return;  // let the effect finish
  if (dx > 50 && abs(dx) > abs(dy)) {
    this->prev_ship();  // swipe right -> previous
  } else if (dx < -50 && abs(dx) > abs(dy)) {
    this->next_ship();  // swipe left -> next
  } else if (dy < -50 && abs(dy) > abs(dx)) {
    this->start_dock_game();  // swipe up -> docking minigame
  } else if (dx * dx + dy * dy < 25 * 25) {
    this->next_ship();  // tap
  }
}


// ---------------------------------------------------------------------------
// Docking minigame. The station rolls in front of us with its slot facing our
// way. Touch the space view to steer towards that point (the station drifts),
// hold the clock panel to thrust, and arrive with the slot lying level, centred
// and below the safe speed. Each dock speeds up the roll and the drift.
// ---------------------------------------------------------------------------
static const float GAME_START_DIST = 1500.0f;
static const float GAME_BASE_SPEED = 80.0f;   // coasting speed (units/s)
static const float GAME_MAX_SPEED = 420.0f;
static const float GAME_SAFE_SPEED = 230.0f;  // faster than this at the slot = crash
static const float GAME_SLOT_R = 28.0f;       // how far off-centre we may be (units)
static const float GAME_STEER = 95.0f;        // sideways steering rate (units/s)
static const uint32_t GAME_CRASH_MS = 1400;
static const uint32_t GAME_OVER_MS = 10000;
static const Color GAME_RED(255, 60, 60);
static const Color GAME_GREEN(60, 255, 90);

// how far the slot is from lying level (0 = level, pi/2 = upright)
static float slot_tilt(float roll) {
  float a = fmodf(roll, 3.14159265f);
  if (a < 0)
    a += 3.14159265f;
  return fabsf(a - 1.5707963f);
}

static float game_tolerance(int level) {
  float t = 0.32f - 0.02f * (level - 1);  // about 18 degrees, tightening to 11
  return t < 0.19f ? 0.19f : t;
}

void EliteClock::start_dock_game() {
  if (this->game_ != GAME_OFF)
    return;
  int station = -1;
  for (int i = 0; i < NUM_SHIPS; i++)
    if (strcmp(SHIPS[i].name, "Coriolis Station") == 0)
      station = i;
  if (station < 0)
    return;
  this->game_saved_ship_ = this->ship_;
  this->target_ = -1;  // drop any scanner contact that was about to fly in
  this->phase_ = PHASE_SHOW;  // cut short any effect that was playing
  this->set_ship(station, false);
  this->touching_ = false;
  float front = 0;
  for (int i = 0; i < SHIPS[station].num_verts; i++)
    front = std::max(front, (float) SHIPS[station].verts[i].z);
  this->dock_front_ = front;
  this->game_level_ = 1;
  this->game_score_ = 0;
  this->new_dock_round_();
  this->show_message("Steer: touch view  Thrust: hold panel", 5);
  ESP_LOGI(TAG, "Docking game started");
}

void EliteClock::stop_dock_game() {
  if (this->game_ == GAME_OFF)
    return;
  this->game_ = GAME_OFF;
  // A finger still held from the game (thrust or steering) must not count as a
  // long press or a tap once we're back on the clock
  this->long_fired_ = true;
  this->view_off_[0] = this->view_off_[1] = 0;
  this->message_.clear();
  this->set_ship(this->game_saved_ship_, true);
  ESP_LOGI(TAG, "Docking game over: score %d (best %d)", this->game_score_, this->game_best_);
}

void EliteClock::new_dock_round_() {
  this->game_ = GAME_FLY;
  this->game_t0_ = millis();
  this->dist_ = GAME_START_DIST;
  this->game_speed_ = GAME_BASE_SPEED;
  this->game_roll_ = frand() * 6.2832f;
  float spin = 0.55f + 0.12f * (this->game_level_ - 1);
  if (spin > 1.6f)
    spin = 1.6f;
  this->game_spin_ = (random_uint32() & 1) ? spin : -spin;
  float a = frand() * 6.2832f, r = 60.0f + frand() * 70.0f;
  this->game_off_[0] = cosf(a) * r;
  this->game_off_[1] = sinf(a) * r;
  float da = frand() * 6.2832f, dv = 10.0f + 5.0f * (this->game_level_ - 1);
  this->game_drift_[0] = cosf(da) * dv;
  this->game_drift_[1] = sinf(da) * dv;
  this->game_thrust_ = false;
}

void EliteClock::update_game_(float dt) {
  uint32_t el = millis() - this->game_t0_;
  if (this->game_ == GAME_DOCKED) {
    if (el >= TUNNEL_MS) {
      this->game_level_++;
      this->new_dock_round_();
      char buf[24];
      snprintf(buf, sizeof(buf), "Level %d", this->game_level_);
      this->show_message(buf, 2.5f);
    }
    return;
  }
  if (this->game_ == GAME_CRASH) {
    if (el >= GAME_CRASH_MS) {
      this->game_ = GAME_OVER;
      this->game_t0_ = millis();
    }
    return;
  }
  if (this->game_ == GAME_OVER) {
    if (el >= GAME_OVER_MS)
      this->stop_dock_game();
    return;
  }

  // ---- flying ----
  this->game_thrust_ = this->touching_ && this->touch_y_ > DIVIDER_Y;
  if (this->game_thrust_)
    this->game_speed_ = std::min(GAME_MAX_SPEED, this->game_speed_ + 260.0f * dt);
  else
    this->game_speed_ = std::max(GAME_BASE_SPEED, this->game_speed_ - 200.0f * dt);
  this->dist_ -= this->game_speed_ * dt;

  // steer towards the touched point: whatever is there swings towards the centre
  if (this->touching_ && this->touch_y_ < DIVIDER_Y) {
    float fx = this->touch_x_ - SHIP_CX, fy = SHIP_CY - this->touch_y_;
    float l = sqrtf(fx * fx + fy * fy);
    if (l > 2.0f) {
      float k = std::min(1.0f, l / 60.0f) * GAME_STEER * dt / l;
      this->game_off_[0] -= fx * k;
      this->game_off_[1] -= fy * k;
    }
  }
  // the station wanders, changing direction slowly
  float turn = frand_s() * 1.5f * dt, c = cosf(turn), s = sinf(turn);
  float dx = this->game_drift_[0], dy = this->game_drift_[1];
  this->game_drift_[0] = c * dx - s * dy;
  this->game_drift_[1] = s * dx + c * dy;
  float lim = this->dist_ * 0.5f;  // keep it on screen
  for (int i = 0; i < 2; i++) {
    this->game_off_[i] += this->game_drift_[i] * dt;
    this->game_off_[i] = std::max(-lim, std::min(lim, this->game_off_[i]));
  }

  // the station rolls about its slot axis, slot facing us
  this->game_roll_ += this->game_spin_ * dt;
  if (this->game_roll_ > 6.2832f)
    this->game_roll_ -= 6.2832f;
  else if (this->game_roll_ < 0)
    this->game_roll_ += 6.2832f;
  float rc = cosf(this->game_roll_), rs = sinf(this->game_roll_);
  float tm[3][3] = {{-rc, -rs, 0}, {-rs, rc, 0}, {0, 0, -1}};
  memcpy(this->m_, tm, sizeof(tm));
  this->view_off_[0] = this->game_off_[0];
  this->view_off_[1] = this->game_off_[1];

  // reached the slot?
  if (this->dist_ > this->dock_front_ + 24.0f)
    return;
  float off = sqrtf(this->game_off_[0] * this->game_off_[0] + this->game_off_[1] * this->game_off_[1]);
  float tilt = slot_tilt(this->game_roll_), tol = game_tolerance(this->game_level_);
  this->game_reason_ = nullptr;
  if (this->game_speed_ > GAME_SAFE_SPEED)
    this->game_reason_ = "Too fast!";
  else if (off > GAME_SLOT_R)
    this->game_reason_ = "Missed the slot";
  else if (tilt > tol)
    this->game_reason_ = "Slot not level";
  this->game_t0_ = millis();
  if (this->game_reason_ != nullptr) {
    this->game_ = GAME_CRASH;
    this->game_best_ = std::max(this->game_best_, this->game_score_);
    this->message_.clear();
    ESP_LOGD(TAG, "Crash: %s (speed %.0f, off %.0f, tilt %.0f deg)", this->game_reason_, this->game_speed_, off,
             tilt * 57.3f);
  } else {
    int pts = 100 * this->game_level_ + (int) (50.0f * (1.0f - tilt / tol)) + (int) (50.0f * (1.0f - off / GAME_SLOT_R));
    this->game_score_ += pts;
    this->game_best_ = std::max(this->game_best_, this->game_score_);
    this->game_ = GAME_DOCKED;
    this->phase_start_ = this->game_t0_;  // draw_tunnel_() times itself from this
    char buf[24];
    snprintf(buf, sizeof(buf), "Docked! +%d", pts);
    this->show_message(buf, 2.0f);
  }
}

void EliteClock::draw_game_view_(display::Display &it, float dt) {
  const Theme &th = THEMES[this->theme_];
  uint32_t el = millis() - this->game_t0_;
  char buf[48];
  if (this->game_ == GAME_FLY) {
    if (this->starfield_)
      this->draw_stars_(it, dt, this->game_speed_ / GAME_BASE_SPEED);
    this->draw_ship_(it);
    // gunsight-style crosshair marks our flight path
    const int cx = SHIP_CX, cy = SHIP_CY;
    it.horizontal_line(cx - 12, cy, 7, th.text);
    it.horizontal_line(cx + 6, cy, 7, th.text);
    it.vertical_line(cx, cy - 12, 7, th.text);
    it.vertical_line(cx, cy + 6, 7, th.text);
  } else if (this->game_ == GAME_DOCKED) {
    if (this->starfield_)
      this->draw_stars_(it, dt, 6.0f + 40.0f * el / (float) TUNNEL_MS);
    this->draw_tunnel_(it);
  } else if (this->game_ == GAME_CRASH) {
    // white flash, then the canopy cracks and the screen fills with static
    it.start_clipping(display::Rect(VIEW_X, VIEW_Y, VIEW_W, VIEW_H));
    if (el < 140) {
      it.filled_rectangle(VIEW_X, VIEW_Y, VIEW_W, VIEW_H, Color(255, 255, 255));
    } else {
      float f = 1.0f - (el - 140) / (float) (GAME_CRASH_MS - 140);
      int n = (int) (160 * f);
      for (int i = 0; i < n; i++) {
        int x = VIEW_X + random_uint32() % VIEW_W, y = VIEW_Y + random_uint32() % VIEW_H;
        it.horizontal_line(x, y, 2 + random_uint32() % 10, (i & 1) ? GAME_RED : th.text);
      }
      // cracks radiating from the impact point (fixed pattern, seeded by the round)
      uint32_t seed = this->game_t0_ | 1;
      for (int k = 0; k < 7; k++) {
        float a = k * 0.9f + (seed % 7) * 0.3f;
        float x = SHIP_CX, y = SHIP_CY;
        for (int j = 0; j < 4; j++) {
          seed = seed * 1103515245u + 12345u;
          float aa = a + ((seed >> 16) % 100 - 50) * 0.008f;
          float len = 18.0f + (seed >> 8) % 30;
          float nx = x + cosf(aa) * len, ny = y + sinf(aa) * len;
          this->line_clipped_(it, x, y, nx, ny, th.text);
          x = nx;
          y = ny;
        }
      }
    }
    it.end_clipping();
    this->draw_text_centered_(it, SCREEN_W / 2, DIVIDER_Y - 24, this->game_reason_ ? this->game_reason_ : "", 1, GAME_RED);
  } else if (this->game_ == GAME_OVER) {
    if (this->starfield_)
      this->draw_stars_(it, dt, 1.0f);
    this->draw_text_centered_(it, SCREEN_W / 2, 40, "GAME OVER", 3, th.accent);
    this->draw_text_centered_(it, SCREEN_W / 2, 74, this->game_reason_ ? this->game_reason_ : "", 1, GAME_RED);
    snprintf(buf, sizeof(buf), "Score %d", this->game_score_);
    this->draw_text_centered_(it, SCREEN_W / 2, 96, buf, 2, th.text);
    snprintf(buf, sizeof(buf), "Best %d   Docked %d", this->game_best_, this->game_level_ - 1);
    this->draw_text_centered_(it, SCREEN_W / 2, 122, buf, 1, th.text);
    if (el > 1000)
      this->draw_text_centered_(it, SCREEN_W / 2, DIVIDER_Y - 16, "Tap to return to the clock", 1, th.accent);
  }

  // header
  snprintf(buf, sizeof(buf), "Docking  Level %d", this->game_level_);
  this->draw_text_centered_(it, SCREEN_W / 2, 5, buf, 1, th.text);

  // flashing messages (Docked!, Level n, instructions)
  if (!this->message_.empty()) {
    if ((int32_t) (this->message_until_ - millis()) <= 0)
      this->message_.clear();
    else if ((millis() / 500) % 2 == 0 || this->game_ != GAME_FLY)
      this->draw_text_centered_(it, SCREEN_W / 2, DIVIDER_Y - 14, this->message_.c_str(), 1, th.accent);
  }
}

void EliteClock::draw_game_hud_(display::Display &it) {
  const Theme &th = THEMES[this->theme_];
  char buf[32];
  const int top = DIVIDER_Y + 6;
  const bool flying = this->game_ == GAME_FLY;

  // ---- left: speed bar with the safe limit marked, and range ----
  this->draw_text_(it, 8, top, "SPEED", 1, th.text);
  const int bx = 8, by = top + 12, bw = 104, bh = 9;
  it.rectangle(bx, by, bw, bh, th.frame);
  int fill = (int) ((bw - 2) * this->game_speed_ / GAME_MAX_SPEED);
  bool fast = this->game_speed_ > GAME_SAFE_SPEED;
  if (flying && fill > 0)
    it.filled_rectangle(bx + 1, by + 1, fill, bh - 2, fast ? GAME_RED : GAME_GREEN);
  int safe_x = bx + 1 + (int) ((bw - 2) * GAME_SAFE_SPEED / GAME_MAX_SPEED);
  it.vertical_line(safe_x, by - 3, bh + 6, th.accent);
  if (flying) {
    float range = std::max(0.0f, this->dist_ - this->dock_front_ - 24.0f);
    snprintf(buf, sizeof(buf), "RANGE %4d", (int) range);
  } else {
    snprintf(buf, sizeof(buf), "RANGE    -");
  }
  this->draw_text_(it, 8, top + 27, buf, 1, th.text);

  // ---- centre: slot attitude. The bar is the slot; it must lie flat like the
  //      ship marks either side before we arrive ----
  const int cx = SCREEN_W / 2, cy = top + 20, r = 21;
  it.circle(cx, cy, r, th.frame);
  it.horizontal_line(cx - r - 9, cy, 7, th.text);
  it.horizontal_line(cx + r + 3, cy, 7, th.text);
  if (flying) {
    float tilt = slot_tilt(this->game_roll_);
    bool level = tilt <= game_tolerance(this->game_level_);
    Color sc = level ? GAME_GREEN : th.ship;
    // the slot's long axis on screen: camera (-sin, cos) with y flipped
    float ux = -sinf(this->game_roll_), uy = -cosf(this->game_roll_);
    float vx = -uy, vy = ux;  // across the slot
    for (int k = -2; k <= 2; k++) {
      float ox = vx * k * 0.8f, oy = vy * k * 0.8f;
      it.line(cx + (int) (ux * 16 + ox), cy + (int) (uy * 16 + oy), cx - (int) (ux * 16 - ox),
              cy - (int) (uy * 16 - oy), sc);
    }
  }

  // ---- right: score, best and the time ----
  snprintf(buf, sizeof(buf), "SCORE %d", this->game_score_);
  this->draw_text_right_(it, SCREEN_W - 8, top, buf, 1, th.accent);
  snprintf(buf, sizeof(buf), "BEST %d", this->game_best_);
  this->draw_text_right_(it, SCREEN_W - 8, top + 13, buf, 1, th.text);
  ESPTime t;
  if (this->get_time_(t)) {
    snprintf(buf, sizeof(buf), "%02d:%02d", t.hour, t.minute);
    this->draw_text_right_(it, SCREEN_W - 8, top + 27, buf, 1, th.text);
  }

  // ---- hint along the bottom ----
  const int bottom_y = SCREEN_H - 11;
  if (flying)
    this->draw_text_centered_(it, SCREEN_W / 2, bottom_y, this->game_thrust_ ? "THRUST" : "Hold this panel to thrust", 1,
                              this->game_thrust_ ? GAME_RED : th.accent);
}

}  // namespace elite_clock
}  // namespace esphome
