// this and super can be used in the inline block of a call that is not in a class. They
// refer to the object that is randomized (8.11, 18.7).
module t;
  class Base;
    rand bit [15:0] x;
  endclass

  class C extends Base;
    rand bit [15:0] x;
  endclass

  Base b;
  C c;
  int x = 5;
  int ret;

  initial begin
    c = new;
    b = c;
    ret = c.randomize() with { this.x == 100; super.x == 200; };
    $display("returned %0d: derived %0d, base %0d", ret, c.x, b.x);
  end
endmodule
