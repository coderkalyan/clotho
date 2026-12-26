// local::this and local::super refer to the object whose method makes the call, and local::
// with a plain name reaches its properties too (18.7.1).
module t;
  class Base;
    int lim = 10;
  endclass

  class C extends Base;
    rand bit [15:0] x, y, z;
    int lim = 20;
  endclass

  class CallerBase;
    int lim = 100;
  endclass

  class Caller extends CallerBase;
    int lim = 200;

    function int run(C c);
      return c.randomize() with {
        x == local::this.lim;
        y == local::super.lim;
        z == local::lim + 1;
      };
    endfunction
  endclass

  C c;
  Caller caller;
  int ret;

  initial begin
    c = new;
    caller = new;
    ret = caller.run(c);
    $display("returned %0d: %0d %0d %0d", ret, c.x, c.y, c.z);
  end
endmodule
