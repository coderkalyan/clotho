// In an inline block, super refers to the base class of the object that is randomized, not
// to that of the caller (8.15, 18.7, 18.7.1).
module t;
  class Base;
    rand bit [15:0] x;
  endclass

  class C extends Base;
    rand bit [15:0] x;
  endclass

  class CallerBase;
    int x = 5;
  endclass

  class Caller extends CallerBase;
    function int run(C c);
      return c.randomize() with { super.x == 100; x == 200; };
    endfunction
  endclass

  Base b;
  C c;
  Caller caller;
  int ret;

  initial begin
    c = new;
    b = c;
    caller = new;
    ret = caller.run(c);
    $display("returned %0d: base %0d, derived %0d", ret, b.x, c.x);
  end
endmodule
