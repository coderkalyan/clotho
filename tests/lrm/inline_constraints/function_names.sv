// A function name in the block is that of the object's class where the class has it, and
// local:: names the one of the scope of the call (18.5.11, 18.7, 18.7.1).
module t;
  class C;
    rand int x, y;
    function int f();
      return 1;
    endfunction
  endclass
  function automatic int f();
    return 2;
  endfunction
  C c;
  int ret;
  initial begin
    c = new;
    ret = c.randomize() with { x == f(); y == local::f(); };
    $display("%0d %0d %0d", ret, c.x, c.y);
  end
endmodule
