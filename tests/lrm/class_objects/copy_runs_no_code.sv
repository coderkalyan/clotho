// 8.12 step 1: a shallow copy runs neither the constructor nor the property
// initializers.
module top;
  function automatic int trace(string what, int value);
    $display("%s", what);
    return value;
  endfunction

  class C;
    int x = trace("initializer", 1);
    int y;
    function new(int y);
      $display("constructor");
      this.y = y;
    endfunction
  endclass

  C a, b;
  initial begin
    a = new(2);
    a.x = 3;
    $display("copying");
    b = new a;
    $display("x %0d, y %0d, new object %0d", b.x, b.y, a != b);
  end
endmodule
