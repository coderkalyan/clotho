// 8.17, 6.21: declarations before super.new are initialized on entry to the
// constructor, once, and so before super.new takes its arguments.
module t;
  int calls = 0;

  function automatic int twice(int v);
    calls = calls + 1;
    return v * 2;
  endfunction

  class Base;
    int v;
    function new(int n);
      v = n;
    endfunction
  endclass

  class Derived extends Base;
    int kept;
    function new(int a);
      int first = twice(a);
      int second = first + 1;
      super.new(second);
      kept = first;
    endfunction
  endclass

  initial begin
    Derived d;
    d = new(5);
    $display("passed %0d", d.v);
    $display("kept %0d", d.kept);
    $display("initializer calls %0d", calls);
  end
endmodule
