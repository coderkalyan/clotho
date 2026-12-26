// 18.4: rand members of structures in dynamic arrays and queues, containers in
// structures and arrays, and containers of containers are all random, with their
// sizes as they are, and the objects their handles lead to are randomized.
class Leaf;
  rand bit [15:0] v;
endclass

typedef struct {
  rand bit [15:0] a;
  bit [15:0] plain;
} item_t;

typedef struct {
  rand bit [15:0] data [];
  rand bit [15:0] head;
  rand Leaf leaves [$];
} packet_t;

class C;
  rand item_t q [$];
  rand packet_t p;
  rand bit [15:0] m [][];
  rand bit [15:0] f [2][$];
  rand bit [15:0] g [][3];
  rand Leaf h [2][$];
  constraint c { p.head == 7; }
  function new();
    item_t it;
    it.plain = 9;
    repeat (3) q.push_back(it);
    p.data = new [4];
    begin Leaf x = new; p.leaves.push_back(x); end
    m = new [3];
    foreach (m[i]) m[i] = new [i + 1];
    f[0].push_back(0);
    f[1].push_back(0);
    f[1].push_back(0);
    g = new [2];
    for (int i = 0; i < 2; i++) begin Leaf x = new; h[i].push_back(x); end
  endfunction
endclass

module top;
  C c = new;
  int ok;
  bit zero, changed_leaf, changed_g;
  bit [15:0] old_h, old_g;

  initial begin
    repeat (20) begin
      old_h = c.h[1][0].v;
      old_g = c.g[1][2];
      ok += c.randomize();
      changed_leaf |= c.h[1][0].v != old_h && c.p.leaves[0].v != 0;
      changed_g |= c.g[1][2] != old_g;
    end
    foreach (c.q[i]) zero |= c.q[i].a == 0 || c.q[i].plain != 9;
    foreach (c.p.data[i]) zero |= c.p.data[i] == 0;
    foreach (c.m[i, j]) zero |= c.m[i][j] == 0;
    foreach (c.f[i, j]) zero |= c.f[i][j] == 0;
    $display("ok=%0d zero=%b leaf=%b g=%b head=%0d", ok, zero, changed_leaf, changed_g, c.p.head);
    $display("sizes %0d %0d %0d %0d %0d", c.q.size(), c.p.data.size(), c.m[2].size(), c.f[1].size(), c.g.size());

    c.p.rand_mode(0);
    c.q.delete();
    c.m = new [0];
    c.p.data[0] = 5;
    ok = c.randomize();
    $display("mode off: ok=%0d data[0]=%0d head=%0d %0d", ok, c.p.data[0], c.p.head, c.q.size() + c.m.size());
    ok = std::randomize(c.f);
    $display("scope ok=%0d %b", ok, c.f[1][1] != 0);
  end
endmodule
