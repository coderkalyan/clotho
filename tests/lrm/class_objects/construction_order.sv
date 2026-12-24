// 8.7: the base constructor runs first, then the properties of the class are
// initialized, then the rest of its constructor runs.
module top;
  function automatic int trace(string what, int value);
    $display("%s", what);
    return value;
  endfunction

  class Base;
    int b = trace("base property", 1);
    function new(int a);
      $display("base body: b %0d, a %0d", b, a);
      b = b + a;
    endfunction
  endclass

  class Derived extends Base;
    int d = trace("derived property", b + 10);
    function new();
      super.new(trace("super argument", 5));
      $display("derived body: d %0d", d);
      d = 20;
    endfunction
  endclass

  Derived x;
  initial begin
    x = new;
    $display("done: b %0d, d %0d", x.b, x.d);
  end
endmodule
