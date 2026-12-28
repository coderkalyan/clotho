// A guard on a handle of the caller prevents the access to a member through a null handle
// (18.5.12, 18.7).
module t;
  class Cfg;
    int lim = 200;
  endclass

  class C;
    rand bit [15:0] x;
  endclass

  C c;
  Cfg cfg;
  int ret;

  initial begin
    c = new;
    repeat (2) begin
      ret = c.randomize() with { if (cfg != null) x == cfg.lim; else x == 100; };
      $display("returned %0d: %0d", ret, c.x);
      cfg = new;
    end
  end
endmodule
