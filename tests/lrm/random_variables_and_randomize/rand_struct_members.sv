// 18.4, 18.8: the rand members of a rand unpacked structure are random, in nested
// structures and in arrays of structures too, and each has a mode; the others keep
// their values and are state to the constraints.
class Leaf;
  rand bit [15:0] v;
endclass

typedef struct {
  rand bit [15:0] a;
  bit [15:0] plain;
} inner_t;

typedef struct {
  rand bit [15:0] x [3];
  int kept;
  rand inner_t in;
  inner_t still;
  rand Leaf leaf;
} outer_t;

class C;
  rand outer_t s;
  rand inner_t arr [4];
  constraint c { s.in.a == s.in.plain + 1; arr[2].a == arr[2].plain + s.kept; }
  function new();
    s.leaf = new;
  endfunction
endclass

module top;
  C p = new;
  int ok, i = 1;
  bit [15:0] x0, a1, leaf0;
  inner_t free;
  bit [2:0] changed_x;
  bit [3:0] changed_arr;
  bit changed_leaf, changed_still;

  initial begin
    p.s.in.plain = 10;
    p.s.still.a = 5;
    p.s.kept = 3;
    p.arr[2].plain = 100;
    p.s.x[1].rand_mode(0);
    p.arr[i].rand_mode(0);
    p.arr[3].a.rand_mode(0);
    $display("modes %0d %0d %0d %0d %0d %0d", p.s.x[0].rand_mode(), p.s.x[1].rand_mode(),
             p.arr[0].a.rand_mode(), p.arr[1].a.rand_mode(), p.arr[3].a.rand_mode(),
             p.s.in.a.rand_mode());
    p.s.x[1] = 7;
    p.arr[1].a = 8;
    repeat (30) begin
      x0 = p.s.x[0];
      a1 = p.arr[0].a;
      leaf0 = p.s.leaf.v;
      ok += p.randomize();
      changed_x[0] |= p.s.x[0] != x0;
      changed_arr[0] |= p.arr[0].a != a1;
      changed_leaf |= p.s.leaf.v != leaf0;
      changed_still |= p.s.still.a != 5;
    end
    $display("ok=%0d changed %b %b %b %b", ok, changed_x[0], changed_arr[0], changed_leaf, changed_still);
    $display("kept %0d %0d %0d %0d %0d", p.s.x[1], p.arr[1].a, p.s.in.a, p.arr[2].a, p.s.kept);
    ok = p.randomize() with { s.x[0] == 9; arr[0].a == s.in.a; };
    $display("inline %0d: %0d %0d", ok, p.s.x[0], p.arr[0].a);

    p.s.rand_mode(0);
    $display("s off %0d %0d %0d %0d", p.s.x[2].rand_mode(), p.s.in.a.rand_mode(),
             p.arr[0].a.rand_mode(), p.s.x[0].rand_mode());
    p.s.x.rand_mode(1);
    $display("x on %0d %0d %0d", p.s.x[1].rand_mode(), p.s.in.a.rand_mode(), p.arr[0].a.rand_mode());

    free.plain = 4;
    ok = std::randomize(free);
    $display("scope %0d plain=%0d", ok, free.plain);
  end
endmodule
