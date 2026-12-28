// For a dotted name in a restricted block, the first identifier decides whether it refers
// to the object (18.7).
module t;
  class Cfg;
    int lim;
  endclass

  class C;
    rand bit [15:0] x;
    Cfg cfg;
  endclass

  C c;
  Cfg cfg;
  int ret;

  initial begin
    c = new;
    c.cfg = new;
    c.cfg.lim = 100;
    cfg = new;
    cfg.lim = 200;
    ret = c.randomize() with (x) { x == cfg.lim; };
    $display("(x): %0d, %0d", ret, c.x);
    ret = c.randomize() with (x, cfg) { x == cfg.lim; };
    $display("(x, cfg): %0d, %0d", ret, c.x);
  end
endmodule
