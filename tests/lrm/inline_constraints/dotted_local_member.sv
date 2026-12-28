// A dotted name does not resolve in the object if its last part is a local member that the
// code around the call may not access. It is then the caller's (8.18, 18.7).
module t;
  class Hidden;
    local int lim = 100;
  endclass

  class Open;
    int lim = 200;
  endclass

  class C;
    rand bit [15:0] x;
    Hidden cfg;
  endclass

  C c;
  Open cfg;
  int ret;

  initial begin
    c = new;
    c.cfg = new;
    cfg = new;
    ret = c.randomize() with { x == cfg.lim; };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
