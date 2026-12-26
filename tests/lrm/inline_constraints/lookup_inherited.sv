// An inherited member of the object is found before a variable of the caller (8.13, 18.7).
module t;
  class Base;
    int lim = 100;
  endclass

  class C extends Base;
    rand bit [15:0] x;
  endclass

  C c;
  int lim = 200;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == lim; };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
