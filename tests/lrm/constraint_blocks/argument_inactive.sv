// A variable passed to randomize() is random for that call even if its rand_mode is off,
// and its rand_mode is off again afterwards (18.11).
module t;
  class C;
    rand bit [7:0] x;
    constraint c { x == 200; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x.rand_mode(0);
    c.x = 1;
    ret = c.randomize();
    $display("randomize() returned %0d: %0d", ret, c.x);
    ret = c.randomize(x);
    $display("randomize(x) returned %0d: %0d", ret, c.x);
    $display("mode %0d", c.x.rand_mode());
  end
endmodule
