#include "drawer.h"
#include "engine/run.h"
#include "engine/sdl.h"
#include "engine/sparse_logger.h"
#include "input/input.h"
#include "math/rect.h"
#include "physics/body.h"
#include "physics/math_utils.h"
#include "physics/world.h"
#include "render/color.h"
#include "render/framebuffer.h"

#include <optional>
#include <set>

namespace {

math::Vec2 to_world(const math::Vec2 center, const math::Vec2 local, const float a) {
  // left-handed rotation matrix
  const float x = std::cos(a) * local.x + std::sin(a) * local.y;
  const float y = -std::sin(a) * local.x + std::cos(a) * local.y;

  return center + math::Vec2{x, y};
}

void render_body(const Drawer& drawer, render::Framebuffer& fb, const physics::Body& body, uint32_t color) {
  auto visitor = Overloaded{
      [&](const physics::shape::Circle& c) { drawer.debug_circle(fb, body.position, c.radius, body.rotation, color); },
      [&](const physics::shape::Polygon& p) {
        const int count = p.points.capacity();

        for (int i = 0; i < count; ++i) {
          const int next = (i + 1) % count;

          drawer.line(fb,
                      to_world(body.position, p.points[i], body.rotation),
                      to_world(body.position, p.points[next], body.rotation),
                      color);
        }
      },
  };

  return std::visit(visitor, body.shape());
}

struct PolygonSeparation {
  float distance;
  math::Vec2 axis; // unit outward normal of the reference face (points out of polygon `a`)
  math::Vec2 point;
};

void clip_segment_to_line() {}

PolygonSeparation find_min_separation(const std::vector<math::Vec2>& a, const std::vector<math::Vec2>& b) {
  PolygonSeparation separation = {.distance = std::numeric_limits<float>::lowest()};

  for (int i = 0; i < a.size(); ++i) {
    const int next = (i + 1) % a.size();
    const math::Vec2 edge_normal = physics::math_utils::normal(a[next] - a[i]);

    float min_sep = std::numeric_limits<float>::max();
    math::Vec2 min_vertex;

    for (int j = 0; j < b.size(); ++j) {
      const float projection = dot(b[j] - a[i], edge_normal);

      if (projection < min_sep) {
        min_sep = projection;
        min_vertex = b[j];
      }
    }

    if (min_sep > separation.distance) {
      separation.distance = min_sep;
      separation.axis = edge_normal;
      separation.point = min_vertex;
    }
  }

  return separation;
}

std::optional<std::vector<physics::Contact>> test(const physics::Body& a,
                                                  const physics::shape::Polygon& a_shape,
                                                  const physics::Body& b,
                                                  const physics::shape::Polygon& b_shape) {
  const auto a_points = physics::math_utils::to_world(a.position, a_shape.points, a.rotation);
  const auto b_points = physics::math_utils::to_world(b.position, b_shape.points, b.rotation);

  const auto ab_separation = find_min_separation(a_points, b_points);

  if (ab_separation.distance >= 0) {
    return {};
  }

  const auto ba_separation = find_min_separation(b_points, a_points);

  if (ba_separation.distance >= 0) {
    return {};
  }

  physics::Contact contact;

  if (ab_separation.distance > ba_separation.distance) {
    contact.point_a = ab_separation.point - ab_separation.axis * ab_separation.distance;
    contact.point_b = ab_separation.point;
    contact.normal = ab_separation.axis;
    contact.depth = -ab_separation.distance;
  } else {
    contact.point_a = ba_separation.point;
    contact.point_b = ba_separation.point - ba_separation.axis * ba_separation.distance;
    contact.normal = -ba_separation.axis;
    contact.depth = -ba_separation.distance;
  }

  return std::vector{contact};
}

} // namespace

int main(int argc, char* argv[]) {
  constexpr engine::SdlSettings settings{
      .width = 1000,
      .height = 800,
      .scale = 1,
      .enable_v_sync = true,
  };

  constexpr engine::AppConfig app_config = {
      .sdl_settings = settings,
      .background = render::color::near_black,
  };

  constexpr float pixels_per_meter = 20.0f;
  Drawer drawer(pixels_per_meter);
  engine::SparseLogger logger;

  bool is_holding = false;
  int held_particle = 0;
  math::Vec2 pointer;

  physics::World world{};

  // world.add_body(physics::Body{0.0f, 0.3f, 0.4f, physics::shape::box(48.0f, 2.0f), math::Vec2{25.0f, 2.0f}});
  // world.add_body(physics::Body{0.0f, 0.3f, 0.4f, physics::shape::box(2.0f, 28.0f), math::Vec2{2.0f, 17.0f}});
  // world.add_body(physics::Body{0.0f, 0.3f, 0.4f, physics::shape::box(2.0f, 28.0f), math::Vec2{48.0f, 17.0f}});
  // world.add_body(physics::Body{0.0f, 0.3f, 0.4f, physics::shape::box(6.0f, 6.0f), math::Vec2{30.0f, 18.0f}});
  // world.add_body(physics::Body{0.0f, 0.3f, 0.4f, physics::shape::Circle(5.0f), math::Vec2{15.0f, 18.0f}});
  //

  world.add_body(physics::Body{0.0f, 0.3f, 0.4f, physics::shape::box(12.0f, 10.0f), math::Vec2{30.0f, 18.0f}});
  world.add_body(physics::Body{0.0f, 0.3f, 0.4f, physics::shape::box(10.0f, 10.0f), math::Vec2{20.0f, 18.0f}});
  world.add_body(physics::Body{0.0f, 0.3f, 0.4f, physics::shape::box(48.0f, 2.0f), math::Vec2{25.0f, 2.0f}});
  world.bodies()[1]->rotation = -0.1f;

  auto update = [&world](const float dt, const input::InputState& input) { world.update(dt); };

  auto read_input = [&world, &pointer](const input::InputState& state, const input::InputEvents& events) {
    pointer = {.x = state.cursor_position.x / pixels_per_meter,
               .y = (settings.height - state.cursor_position.y) / pixels_per_meter};

    world.bodies()[1]->position = pointer;

    // if (events.primary == input::Event::Released) {
    //   world.add_body(physics::Body{1.0f, 0.4f, 0.4f, physics::shape::Circle(1.0f), pointer});
    // }
    //
    // if (events.secondary == input::Event::Released) {
    //   world.add_body(physics::Body{1.0f, 0.4f, 0.4f, physics::shape::box(2.0f, 2.0f), pointer});
    // }
  };

  auto render = [&world, &is_holding, &held_particle, &pointer, &drawer](render::Framebuffer& fb) {
    const auto& bodies = world.bodies();

    if (is_holding) {
      drawer.line(fb, bodies[held_particle]->position, pointer, render::color::red);
    }

    for (auto& body : bodies) {
      render_body(drawer, fb, *body, render::color::white);
    }

    const auto maybe_contacts = test(*world.bodies()[2],
                                     get<physics::shape::Polygon>(world.bodies()[2]->shape()),
                                     *world.bodies()[1],
                                     std::get<physics::shape::Polygon>(world.bodies()[1]->shape()));

    if (maybe_contacts.has_value()) {
      const auto contacts = *maybe_contacts;

      for (auto& contact : contacts) {
        drawer.filled_circle(fb, contact.point_a, 0.2f, render::color::cyan);
        drawer.filled_circle(fb, contact.point_b, 0.2f, render::color::magenta);
      }
    }
  };

  return engine::run(app_config, read_input, update, render);
}
