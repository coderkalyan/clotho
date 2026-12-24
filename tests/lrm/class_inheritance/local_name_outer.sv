// 8.18, 23.9: a local member of the base class is not visible in a subclass, so the
// search for its name continues in the scope around the class.
module t;
  int x = 5;

  function automatic int f();
    return 6;
  endfunction

  class Base;
    local int x = 1;
    local function int f();
      return 2;
    endfunction
    function int read();
      return x;
    endfunction
    function int call();
      return f();
    endfunction
  endclass

  class Derived extends Base;
    function int read_outer();
      return x;
    endfunction
    function int call_outer();
      return f();
    endfunction
  endclass

  initial begin
    Derived d;
    d = new;
    $display("in base: property %0d method %0d", d.read(), d.call());
    $display("in subclass: property %0d", d.read_outer());
    $display("in subclass: method %0d", d.call_outer());
  end
endmodule
