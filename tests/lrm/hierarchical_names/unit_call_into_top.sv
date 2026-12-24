// 3.12.1: a subroutine of the compilation unit can call one through its full path name.
function int g();
  return top.f();
endfunction

module top;
  function int f();
    static int n = 0;
    n++;
    return n;
  endfunction

  initial begin
    $display("unit %0d", g());
    $display("module %0d", f());
    $display("unit %0d", g());
  end
endmodule
