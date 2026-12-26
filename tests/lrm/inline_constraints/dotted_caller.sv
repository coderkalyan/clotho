// A dotted name that does not resolve in the object's class is resolved in the scope of the
// call: a member of an object or of a structure, or a hierarchical name (18.7, 23.7).
module t;
  class Cfg;
    int lim = 100;
  endclass

  class C;
    rand bit [15:0] x, y, z;
  endclass

  struct { int size; } s;
  int top = 300;
  C c;
  Cfg cfg;
  int ret;

  initial begin
    c = new;
    cfg = new;
    s.size = 200;
    ret = c.randomize() with { x == cfg.lim; y == s.size; z == t.top; };
    $display("returned %0d: %0d %0d %0d", ret, c.x, c.y, c.z);
  end
endmodule
