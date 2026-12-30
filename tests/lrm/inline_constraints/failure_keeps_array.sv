// A call that fails does not resize an array, whether the block has no solution or an
// evaluation error (18.5.12, 18.6.3, 18.7).
module t;
  class Cfg;
    int lim;
  endclass

  class C;
    rand bit [15:0] data[];
    rand bit [15:0] x;
  endclass

  C c;
  Cfg cfg;
  int ret;

  initial begin
    c = new;
    c.data = '{7, 8};
    c.x = 5;
    ret = c.randomize() with { data.size() == 4; data[0] == 1; data[0] == 2; };
    $display("no solution: %0d, size %0d: %0d %0d, x %0d", ret, c.data.size(), c.data[0],
             c.data[1], c.x);
    ret = c.randomize() with { data.size() == 4; x == cfg.lim; };
    $display("error: %0d, size %0d: %0d %0d, x %0d", ret, c.data.size(), c.data[0],
             c.data[1], c.x);
  end
endmodule
