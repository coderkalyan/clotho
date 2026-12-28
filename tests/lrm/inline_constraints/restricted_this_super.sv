// In a restricted block, this and super refer to the object that is randomized, whether or
// not the name after them is listed. local::this and local::super are the caller's (18.7,
// 18.7.1).
module t;
  class Base;
    int z = 3;
  endclass

  class C extends Base;
    rand bit [15:0] x;
    int y = 1;
  endclass

  class CallerBase;
    int z = 30;
  endclass

  class Caller extends CallerBase;
    int y = 20;

    function void run(C c);
      int ret;
      ret = c.randomize() with (x) { x == this.y + super.z; };
      $display("not listed: %0d, %0d", ret, c.x);
      ret = c.randomize() with (x, y, z) { x == this.y + super.z + 100; };
      $display("listed: %0d, %0d", ret, c.x);
      ret = c.randomize() with () { this.x == this.y + super.z + 200; };
      $display("empty list: %0d, %0d", ret, c.x);
      ret = c.randomize() with (x, y, z) { x == local::this.y + local::super.z; };
      $display("local: %0d, %0d", ret, c.x);
    endfunction
  endclass

  C c;
  Caller caller;

  initial begin
    c = new;
    caller = new;
    caller.run(c);
  end
endmodule
