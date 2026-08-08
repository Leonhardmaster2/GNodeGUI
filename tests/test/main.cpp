#include <cstdlib>
#include <iostream>

#include <QApplication>
#include <QFont>
#include <QTimer>

#include "gnodegui/graph_viewer.hpp"
#include "gnodegui/graphics_comment.hpp"
#include "gnodegui/graphics_group.hpp"
#include "gnodegui/graphics_node.hpp"
#include "gnodegui/logger.hpp"
#include "gnodegui/node_proxy.hpp"
#include "gnodegui/style.hpp"

// --- dummy model node: configurable caption / category / ports so the
//     sandbox graph can exercise every styling path without a backend

class DummyNode
{
public:
  struct Port
  {
    std::string    caption;
    gngui::PortType type;
    std::string    data_type;
  };

  DummyNode(std::string id,
            std::string caption,
            std::string category,
            std::vector<Port> ports,
            std::string comment = "")
      : id(id), caption(caption), category(category), ports(ports), comment(comment)
  {
  }

  void do_something() const
  {
    std::cout << "DummyNode with id " << id << " does something\n";
  }

  std::string get_caption() const { return this->caption; }

  std::string get_category() const { return this->category; }

  std::string get_comment() const { return this->comment; }

  void *get_data_ref(int /*port_index*/) const
  {
    // dummy, does nothing
    return nullptr;
  }

  std::string get_data_type(int port_index) const
  {
    return this->ports[size_t(port_index)].data_type;
  }

  std::string get_id() const { return this->id; }

  int get_nports() const { return int(this->ports.size()); }

  std::string get_port_caption(int port_index) const
  {
    return this->ports[size_t(port_index)].caption;
  }

  gngui::PortType get_port_type(int port_index) const
  {
    return this->ports[size_t(port_index)].type;
  }

  std::string get_tool_tip_text() const { return this->caption + " (" + this->category + ")"; }

  void set_id(const std::string &new_id) { this->id = new_id; }

private:
  std::string          id;
  std::string          caption;
  std::string          category;
  std::vector<Port>    ports;
  std::string          comment;
};

// On Windows <windef.h> gets pulled in transitively and defines IN and OUT as
// empty SAL annotation macros, which would swallow the PortType enumerator
// names below. Drop them; nothing here wants the annotations.
#ifdef IN
#undef IN
#endif
#ifdef OUT
#undef OUT
#endif

constexpr auto IN = gngui::PortType::IN;
constexpr auto OUT = gngui::PortType::OUT;

// --- node factory: builds a fresh DummyNode for a requested type. A real
//     app has a proper factory; here we give each known type a small port
//     template so newly-added nodes have realistic pins, and fall back to a
//     generic float in/out node for anything unknown.

static std::shared_ptr<DummyNode> make_node(const std::string &type,
                                            const std::string &category,
                                            const std::string &id)
{
  using P = DummyNode::Port;
  std::vector<P> ports;

  if (type == "NoiseFbm")
    ports = {{"out1", OUT, "float"}, {"out2", OUT, "image"}};
  else if (type == "Seed")
    ports = {{"out1", OUT, "int"}, {"out2", OUT, "float"}};
  else if (type == "Thermal Erosion")
    ports = {{"in1", IN, "float"}, {"mask", IN, "mask"}, {"out1", OUT, "float"}};
  else if (type == "River Carve")
    ports = {{"in1", IN, "float"}, {"in2", IN, "float"},
             {"out1", OUT, "float"}, {"out2", OUT, "image"}};
  else if (type == "Mask Combine")
    ports = {{"in1", IN, "mask"}, {"in2", IN, "mask"}, {"out1", OUT, "mask"}};
  else if (type == "Feature Scale")
    ports = {{"in1", IN, "float"}, {"out1", OUT, "float"}};
  else if (type == "Downcutting")
    ports = {{"in1", IN, "float"}, {"in2", IN, "float"}, {"out1", OUT, "float"}};
  else if (type == "Clamp")
    ports = {{"in1", IN, "float"}, {"out1", OUT, "float"}};
  else
    ports = {{"in1", IN, "float"}, {"out1", OUT, "float"}};

  return std::make_shared<DummyNode>(id, type, category, ports);
}

// --- application

int main(int argc, char *argv[])
{
  QApplication app(argc, argv);

  // plain system sans, no family override (design rule); the previous
  // "Roboto" does not exist on this machine and cost a 400ms font scan
  QFont font;
  font.setPointSize(10);
  app.setFont(font);

  gngui::Logger::log()->info("Starting test application...");

  gngui::Logger::log()->info("Updating graph parameters...");

  gngui::GraphViewer ed = gngui::GraphViewer();

  std::map<std::string, std::string> ni = {
      {"NoiseFbm", "Primitive"},
      {"Thermal Erosion", "Erosion"},
      {"River Carve", "Flow"},
      {"Mask Combine", "Selective"},
      {"Feature Scale", "Scale"},
      {"Downcutting", "Downcutting"},
      {"Seed", "Other"},
      {"Clamp", "Math/Range/Bound"},
  };
  ed.set_node_inventory(ni);

  // keep dynamically-created model nodes alive for the app's lifetime
  auto created_nodes = std::make_shared<std::vector<std::shared_ptr<DummyNode>>>();
  int  create_counter = 0;

  // right-click menu / drops ask for a new node by type; build it here and
  // add it to the scene (this is the factory the sandbox was missing)
  auto create_node = [&ed, ni, created_nodes, &create_counter](
                         const std::string &type, QPointF scene_pos)
  {
    auto        it = ni.find(type);
    std::string category = (it != ni.end()) ? it->second : "Other";
    std::string id = "new_" + std::to_string(create_counter++);

    auto model = make_node(type, category, id);
    created_nodes->push_back(model);
    ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(model)), scene_pos, id);
  };

  QObject::connect(&ed,
                   &gngui::GraphViewer::new_node_request,
                   [create_node](const std::string &type, QPointF scene_pos)
                   { create_node(type, scene_pos); });

  // --- nodes: varied categories (accent cycling), port counts, captions

  auto noise = std::make_shared<DummyNode>(
      "noise", "NoiseFbm", "Primitive",
      std::vector<DummyNode::Port>{{"in1", IN, "float"},
                                    {"in2", IN, "float"},
                                    {"out1", OUT, "float"},
                                    {"in3", IN, "image"},
                                    {"out2", OUT, "image"}});

  auto seed = std::make_shared<DummyNode>(
      "seed", "Seed", "Other",
      std::vector<DummyNode::Port>{{"out1", OUT, "int"}, {"out2", OUT, "float"}});

  auto erosion = std::make_shared<DummyNode>(
      "erosion", "Thermal Erosion", "Erosion",
      std::vector<DummyNode::Port>{{"in1", IN, "float"},
                                    {"mask", IN, "mask"},
                                    {"out1", OUT, "float"}});

  auto flow = std::make_shared<DummyNode>(
      "flow", "River Carve", "Flow",
      std::vector<DummyNode::Port>{{"in1", IN, "float"},
                                    {"in2", IN, "float"},
                                    {"out1", OUT, "float"},
                                    {"out2", OUT, "image"}});

  auto mask = std::make_shared<DummyNode>(
      "mask", "Mask Combine (Selective Processing)", "Selective",
      std::vector<DummyNode::Port>{{"in1", IN, "mask"},
                                    {"in2", IN, "mask"},
                                    {"in3", IN, "mask"},
                                    {"out1", OUT, "mask"},
                                    {"in4", IN, "float"},
                                    {"out2", OUT, "float"}});

  auto scale = std::make_shared<DummyNode>(
      "scale", "Feature Scale", "Scale",
      std::vector<DummyNode::Port>{{"in1", IN, "float"}, {"out1", OUT, "float"}});

  auto downcut = std::make_shared<DummyNode>(
      "downcut",
      "Downcutting with a very long caption that must elide",
      "Downcutting",
      std::vector<DummyNode::Port>{{"in1", IN, "float"},
                                    {"in2", IN, "float"},
                                    {"out1", OUT, "float"}},
      "Base level controls the lowest point the rivers can carve down to; "
      "inhibition dampens lateral spread on steep slopes.");

  auto clamp = std::make_shared<DummyNode>(
      "clamp", "Clamp", "Math/Range/Bound",
      std::vector<DummyNode::Port>{{"in1", IN, "float"},
                                    {"in2", IN, "image"},
                                    {"out1", OUT, "float"},
                                    {"out2", OUT, "image"}});

  // --- add to the scene

  ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(noise)),
              QPointF(60, 120),
              "noise");

  ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(seed)), QPointF(80, 560), "seed");
  ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(erosion)),
              QPointF(380, 60),
              "erosion");
  ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(flow)), QPointF(380, 300), "flow");
  ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(mask)), QPointF(380, 560), "mask");
  ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(scale)),
              QPointF(700, 100),
              "scale");
  ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(downcut)),
              QPointF(700, 320),
              "downcut");
  ed.add_node(QPointer(new gngui::TypedNodeProxy<DummyNode>(clamp)),
              QPointF(1000, 280),
              "clamp");

  // --- pre-made links: a chain (noise -> erosion -> scale -> downcut) to
  //     test alt-drag relinking, plus fan-ins and other data types

  ed.add_link("noise", "out1", "erosion", "in1");   // float, chain 1
  ed.add_link("erosion", "out1", "scale", "in1");   // float, chain 2
  ed.add_link("scale", "out1", "downcut", "in1");   // float, chain 3
  ed.add_link("seed", "out2", "flow", "in1");       // float fan-in
  ed.add_link("flow", "out1", "mask", "in4");       // float fan-in
  ed.add_link("mask", "out2", "downcut", "in2");    // float fan-in
  ed.add_link("mask", "out1", "erosion", "mask");   // mask, right-to-left
  ed.add_link("noise", "out2", "clamp", "in2");     // image

  // --- one group and one comment for chrome coverage

  auto *group = new gngui::GraphicsGroup();
  ed.add_item(group, QPointF(340, 20));
  group->setRect(0, 0, 620, 260);
  group->set_caption("Erosion chain");
  group->set_color(gngui::get_color_from_category("Erosion")); // #cfa143 accent

  auto *comment = new gngui::GraphicsComment();
  ed.add_item(comment, QPointF(700, 620));
  comment->set_comment_text("Drag a wire with Ctrl onto a node to insert it "
                            "inline; Alt-drag a chained node out to bypass it.");

  // --- error / warning badge coverage

  ed.get_graphics_node_by_id("flow")->set_badge(gngui::GraphicsNode::NodeBadge::BADGE_WARNING);
  ed.get_graphics_node_by_id("downcut")->set_badge(gngui::GraphicsNode::NodeBadge::BADGE_ERROR);

  ed.zoom_to_content();
  ed.resize(1280, 860);
  ed.show();

  // interaction self-test (GNGUI_SELFTEST=1): synthesize the gestures
  // against the dummy graph and check the wiring rules
  if (std::getenv("GNGUI_SELFTEST"))
  {
    QTimer::singleShot(600, &ed, [&ed]()
    {
      auto send = [&ed](QEvent::Type type, QPoint p, Qt::MouseButton btn,
                        Qt::MouseButtons btns, Qt::KeyboardModifiers mods)
      {
        QMouseEvent ev(type,
                       QPointF(p),
                       QPointF(p),
                       QPointF(ed.mapToGlobal(p)),
                       btn,
                       btns,
                       mods);
        QApplication::sendEvent(ed.viewport(), &ev);
      };

      auto node_center = [&ed](const char *id)
      {
        auto *n = ed.get_graphics_node_by_id(id);
        return n->scenePos() + n->rect().center();
      };

      auto port_scene = [&ed](const char *id, int port)
      {
        auto *n = ed.get_graphics_node_by_id(id);
        return n->scenePos() + n->get_geometry().port_rects[port].center();
      };

      auto has_link = [&ed](const char *a, const char *b)
      {
        for (auto *l : ed.get_links())
          if (l->get_node_out() && l->get_node_in() &&
              l->get_node_out()->get_id() == a && l->get_node_in()->get_id() == b)
            return true;
        return false;
      };

      int failures = 0;
      auto check = [&failures](bool ok, const char *what)
      {
        std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
        if (!ok)
          failures++;
      };

      // 1. ctrl-drag a wire, drop on empty space -> wire restored
      {
        QPoint mid = ed.mapFromScene(0.5 * (port_scene("seed", 1) + port_scene("flow", 0)));
        QPoint empty = ed.mapFromScene(QPointF(200, 950));
        send(QEvent::MouseButtonPress, mid, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
        send(QEvent::MouseMove, empty, Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
        send(QEvent::MouseButtonRelease, empty, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
        check(has_link("seed", "flow"), "ctrl-drag wire to empty space restores it");
      }

      // 2. ctrl-drag a wire onto a node -> inserted inline
      {
        QPoint mid = ed.mapFromScene(0.5 * (port_scene("noise", 2) + port_scene("erosion", 0)));
        QPoint on_flow = ed.mapFromScene(node_center("flow"));
        send(QEvent::MouseButtonPress, mid, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
        send(QEvent::MouseMove, on_flow, Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
        send(QEvent::MouseButtonRelease, on_flow, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
        check(has_link("noise", "flow") && has_link("flow", "erosion") &&
                  !has_link("noise", "erosion"),
              "ctrl-drag wire onto node inserts it inline");
      }

      // 3. alt-drag a chained node out -> neighbours reconnected
      {
        QPoint on_scale = ed.mapFromScene(node_center("scale"));
        send(QEvent::MouseButtonPress, on_scale, Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
        send(QEvent::MouseButtonRelease, on_scale, Qt::LeftButton, Qt::NoButton, Qt::AltModifier);
        check(has_link("erosion", "downcut") && !has_link("erosion", "scale") &&
                  !has_link("scale", "downcut"),
              "alt-drag pulls node out of chain, reconnecting neighbours");
      }

      // 3b. port-drag connections respect data types: a compatible drag
      //     connects, an incompatible one is rejected. Pairing the two
      //     proves the reject is real, not just a drag that never started.
      auto port_drag = [&](const char *a, int pa, const char *b, int pb)
      {
        QPoint from = ed.mapFromScene(port_scene(a, pa));
        QPoint to = ed.mapFromScene(port_scene(b, pb));
        send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
      };
      {
        // seed.out1 is int; clamp.in1 is float -> incompatible, rejected
        port_drag("seed", 0, "clamp", 0);
        check(!has_link("seed", "clamp"),
              "incompatible data-type connection is rejected");

        // noise.out1 is float; clamp.in1 is float -> compatible, connects
        port_drag("noise", 2, "clamp", 0);
        check(has_link("noise", "clamp"),
              "compatible data-type connection succeeds (drag path works)");
      }

      // 4. wheel zoom is anchored on the cursor and clamped
      {
        auto zoom_of = [&ed]() { return ed.transform().m11(); };
        double z0 = zoom_of();
        QPoint at = ed.mapFromScene(node_center("noise"));
        QPointF scene_before = ed.mapToScene(at);
        for (int i = 0; i < 3; i++)
        {
          QWheelEvent w(QPointF(at), QPointF(ed.mapToGlobal(at)), QPoint(0, 0),
                        QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                        Qt::NoScrollPhase, false);
          QApplication::sendEvent(ed.viewport(), &w);
        }
        QPointF scene_after = ed.mapToScene(at);
        check(zoom_of() > z0, "wheel up increases zoom");
        check((scene_after - scene_before).manhattanLength() < 2.0,
              "wheel zoom stays anchored on the cursor");
        // clamp: spam zoom-in, must not exceed the max
        for (int i = 0; i < 60; i++)
        {
          QWheelEvent w(QPointF(at), QPointF(ed.mapToGlobal(at)), QPoint(0, 0),
                        QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                        Qt::NoScrollPhase, false);
          QApplication::sendEvent(ed.viewport(), &w);
        }
        check(zoom_of() <= 3.0 + 1e-6, "zoom clamped to max");
      }

      // 5. middle-drag pans the view
      {
        QPointF center_before = ed.mapToScene(ed.viewport()->rect().center());
        QPoint  a(400, 400), b(500, 460);
        send(QEvent::MouseButtonPress, a, Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier);
        send(QEvent::MouseMove, b, Qt::NoButton, Qt::MiddleButton, Qt::NoModifier);
        send(QEvent::MouseButtonRelease, b, Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
        QPointF center_after = ed.mapToScene(ed.viewport()->rect().center());
        check((center_after - center_before).manhattanLength() > 1.0,
              "middle-drag pans the view");
      }

      // 5b. dragging a node so its left edge is a few px from another
      //     node's left edge snaps it into exact alignment
      {
        // identity transform so 1 view pixel maps to 1 scene unit, and both
        // nodes parked on screen: only visible neighbours are snap targets
        ed.resetTransform();
        auto *a = ed.get_graphics_node_by_id("seed");
        auto *b = ed.get_graphics_node_by_id("clamp");
        const QPointF a_orig = a->scenePos();
        const QPointF b_orig = b->scenePos();

        // move b so its left edge is 3px right of a's left edge, then
        // nudge it via a small drag to trigger snapping
        double target_left = a_orig.x();
        b->setPos(target_left + 3.0, a_orig.y() + 260.0);

        // scroll both onto the screen: off-screen nodes do not attract
        ed.centerOn(QPointF(a_orig.x() + 60.0, a_orig.y() + 130.0));

        QPoint on_b = ed.mapFromScene(b->scenePos() + QPointF(60, 15));
        QPoint on_b2(on_b.x() + 1, on_b.y() + 1);
        send(QEvent::MouseButtonPress, on_b, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseMove, on_b2, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseButtonRelease, on_b2, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

        check(std::abs(b->scenePos().x() - target_left) < 0.6,
              "node left edge snaps to another node's left edge");

        // 5b-bis. the same alignment, but with the partner scrolled far off
        //         screen, must NOT snap: a large graph offers an alignment
        //         almost everywhere, so distant nodes are not candidates
        {
          const double vh = ed.mapToScene(ed.viewport()->rect())
                                .boundingRect()
                                .height();

          // same 3px offset from a's left edge, but three screens away, and
          // the view follows b so that a is nowhere near the viewport
          b->setPos(a_orig.x() + 3.0, a_orig.y() + 3.0 * vh);
          ed.centerOn(b->scenePos() + QPointF(60.0, 60.0));

          QPoint on = ed.mapFromScene(b->scenePos() + QPointF(60, 15));
          QPoint on2(on.x() + 1, on.y() + 1);
          send(QEvent::MouseButtonPress, on, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
          send(QEvent::MouseMove, on2, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
          send(QEvent::MouseButtonRelease, on2, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

          check(std::abs(b->scenePos().x() - a_orig.x()) > 0.6,
                "an off-screen node is not a snap target");
        }

        // restore original state so later checks see the original graph
        a->setPos(a_orig);
        b->setPos(b_orig);
        ed.deselect_all();
        gngui::GraphicsNode::clear_snap_guides();
      }

      // 6. rubber-band across empty canvas selects the nodes it covers, and
      //    the started/finished signal pair is balanced. Hosts pause their
      //    own selection handling between the two, so a band that never
      //    reports finishing wedges them permanently.
      {
        ed.deselect_all();

        int band_started = 0, band_finished = 0;
        auto c1 = QObject::connect(&ed,
                                   &gngui::GraphViewer::rubber_band_selection_started,
                                   [&band_started]() { band_started++; });
        auto c2 = QObject::connect(&ed,
                                   &gngui::GraphViewer::rubber_band_selection_finished,
                                   [&band_finished]() { band_finished++; });

        QPoint p_seed = ed.mapFromScene(node_center("seed"));
        QPoint start(p_seed.x() - 120, p_seed.y() - 120);
        QPoint end(p_seed.x() + 120, p_seed.y() + 120);
        send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseMove,
             QPoint((start.x() + end.x()) / 2, (start.y() + end.y()) / 2),
             Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

        QObject::disconnect(c1);
        QObject::disconnect(c2);

        check(band_started == 1 && band_finished == 1,
              "plain rubber-band drag emits started and finished exactly once");
        check(!ed.get_selected_node_ids().empty(),
              "rubber-band on empty canvas selects nodes");
      }

      // 7. animate_fit converges on the requested rectangle's zoom
      {
        QRectF target(node_center("noise") - QPointF(100, 100), QSizeF(200, 200));
        ed.animate_fit(target);
        QEventLoop loop; // let the 220ms animation settle
        QTimer::singleShot(400, &loop, &QEventLoop::quit);
        loop.exec();
        double got = ed.transform().m11();
        double expect = std::min(ed.viewport()->width() / target.width(),
                                 ed.viewport()->height() / target.height());
        check(std::abs(got - expect) / expect < 0.05,
              "animate_fit settles on the target zoom");
      }

      // 8. link-style toggle flips every link between Bezier and orthogonal
      {
        auto count_type = [&ed](gngui::LinkType t)
        {
          int n = 0;
          for (auto *l : ed.get_links())
            if (l->get_link_type() == t)
              n++;
          return n;
        };
        int total = (int)ed.get_links().size();
        ed.toggle_link_type();
        int circuit = count_type(gngui::LinkType::CIRCUIT);
        ed.toggle_link_type();
        int cubic = count_type(gngui::LinkType::CUBIC);
        check(total > 0 && circuit == total && cubic == total,
              "link-style toggle switches all links Bezier <-> orthogonal");
      }

      // 9. dropping a node onto a link splices it in on the topmost ports
      {
        ed.deselect_all();
        auto *scale = ed.get_graphics_node_by_id("scale");
        bool  had = has_link("seed", "flow");

        // place 'scale' (float in1 / float out1) so its body overlaps the
        // seed->flow float wire midpoint, then end a drag there
        QPointF a = port_scene("seed", 1);
        QPointF b = port_scene("flow", 0);
        QPointF mid = 0.5 * (a + b);
        scale->setPos(mid - QPointF(60, 20));

        QPoint on = ed.mapFromScene(scale->scenePos() + QPointF(60, 15));
        send(QEvent::MouseButtonPress, on, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseMove, QPoint(on.x() + 2, on.y() + 2), Qt::NoButton,
             Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseButtonRelease, QPoint(on.x() + 2, on.y() + 2),
             Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

        check(had && !has_link("seed", "flow") && has_link("seed", "scale") &&
                  has_link("scale", "flow"),
              "dropping a node on a link splices it inline");
      }

      // 9b. a node that is already wired into the graph is being *moved*,
      //     not inserted: dragging it across an unrelated wire must leave
      //     the graph exactly as it was
      {
        ed.deselect_all();
        auto *scale = ed.get_graphics_node_by_id("scale");

        // after check 9 scale is connected: seed -> scale -> flow
        gngui::GraphicsLink *victim = nullptr;
        for (auto *l : ed.get_links())
          if (l->get_node_out() != scale && l->get_node_in() != scale)
          {
            victim = l;
            break;
          }

        bool ok = false;
        if (victim)
        {
          const std::string out_id = victim->get_node_out()->get_id();
          const std::string in_id = victim->get_node_in()->get_id();
          const size_t      n_before = ed.get_links().size();

          QPointF mid = victim->path().pointAtPercent(0.5);
          scale->setPos(mid - QPointF(60, 20));

          QPoint on = ed.mapFromScene(scale->scenePos() + QPointF(60, 15));
          send(QEvent::MouseButtonPress, on, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
          send(QEvent::MouseMove, QPoint(on.x() + 2, on.y() + 2), Qt::NoButton,
               Qt::LeftButton, Qt::NoModifier);
          send(QEvent::MouseButtonRelease, QPoint(on.x() + 2, on.y() + 2),
               Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

          ok = has_link(out_id.c_str(), in_id.c_str()) &&
               ed.get_links().size() == n_before;
        }

        check(ok, "an already-connected node dropped on a wire does not splice");
      }

      // 10. dragging a connected node so its port is a few px off the port
      //     it links to snaps the wire perfectly straight (same Y)
      {
        ed.deselect_all();
        // identity transform, both endpoints on screen: pin snapping only
        // considers visible neighbours
        ed.resetTransform();
        auto *links = new std::vector<gngui::GraphicsLink *>(ed.get_links());
        gngui::GraphicsLink *L = links->empty() ? nullptr : links->front();
        bool ok = false;
        if (L)
        {
          auto *no = L->get_node_out();
          auto *ni = L->get_node_in();
          int   po = L->get_port_out_index();
          int   pi = L->get_port_in_index();

          auto port_y = [](gngui::GraphicsNode *n, int p)
          { return n->scenePos().y() + n->get_geometry().port_rects[p].center().y(); };

          const QPointF center = ed.mapToScene(ed.viewport()->rect().center());
          no->setPos(center.x() - 220.0, center.y() - 40.0);

          // move the input node so its port sits 4px below the out port
          double out_y = port_y(no, po);
          double cur_in_off = ni->get_geometry().port_rects[pi].center().y();
          ni->setPos(center.x() + 60.0, out_y - cur_in_off + 4.0);

          QPoint on = ed.mapFromScene(ni->scenePos() + QPointF(60, 8));
          send(QEvent::MouseButtonPress, on, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
          send(QEvent::MouseMove, QPoint(on.x(), on.y() + 1), Qt::NoButton,
               Qt::LeftButton, Qt::NoModifier);
          send(QEvent::MouseButtonRelease, QPoint(on.x(), on.y() + 1),
               Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

          ok = std::abs(port_y(no, po) - port_y(ni, pi)) < 0.6;
        }
        check(ok, "dragging a connected node snaps the wire straight (pin align)");
        delete links;
      }

      // 11. snapping works during a multi-node (group) drag: the anchor
      //     snaps and the followers move rigidly with it
      {
        ed.deselect_all();
        // identity transform so 1 view pixel maps to 1 scene unit
        ed.resetTransform();
        auto *anchor = ed.get_graphics_node_by_id("seed");
        auto *follow = ed.get_graphics_node_by_id("mask");
        auto *ref = ed.get_graphics_node_by_id("clamp");

        // reference node whose left edge is the snap target, kept on-screen
        QPointF ref_scene = ed.mapToScene(ed.viewport()->rect().center());
        double  target_left = ref_scene.x();
        ref->setPos(target_left, ref_scene.y() + 60);

        // place the anchor so a small drag lands its left edge ~2px from the
        // target, then select anchor + follower as a group
        anchor->setPos(target_left - 20.0, ref_scene.y() - 160);
        follow->setPos(target_left - 20.0, ref_scene.y() - 40);
        anchor->setSelected(true);
        follow->setSelected(true);
        const QPointF follow_off = follow->pos() - anchor->pos();

        // drag the whole group right by ~18px: the anchor's left edge should
        // snap onto ref's left edge, and the follower should track exactly
        QPoint p0 = ed.mapFromScene(anchor->scenePos() + QPointF(60, 12));
        QPoint p1(p0.x() + 18, p0.y());
        send(QEvent::MouseButtonPress, p0, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseMove, QPoint(p0.x() + 9, p0.y()), Qt::NoButton,
             Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseMove, p1, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        send(QEvent::MouseButtonRelease, p1, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);

        bool anchor_snapped = std::abs(anchor->scenePos().x() - target_left) < 0.6;
        bool group_rigid =
            (follow->pos() - anchor->pos() - follow_off).manhattanLength() < 0.6;
        check(anchor_snapped && group_rigid,
              "group drag snaps the anchor and moves followers rigidly");
      }

      std::cout << (failures ? "SELFTEST FAILED" : "SELFTEST OK") << std::endl;

      if (!std::getenv("GNGUI_SHOT"))
        QApplication::quit();
    });
  }

  // visual check hook: GNGUI_SHOT=/path/to/shot.png grabs the view once
  // and exits (used to verify styling headlessly)
  if (const char *shot = std::getenv("GNGUI_SHOT"))
  {
    const std::string path(shot);
    QTimer::singleShot(1200, &ed, [&ed, path]()
                       {
                         ed.save_screenshot(path);
                         std::cout << "screenshot saved to " << path << std::endl;
                         QApplication::quit();
                       });
  }

  return app.exec();
}

#include "main.moc" // <--- REQUIRED for moc on main.cpp
