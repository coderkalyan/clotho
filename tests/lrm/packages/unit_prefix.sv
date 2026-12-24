// 3.12.1: $unit:: reaches a compilation-unit item that a local declaration hides.
int b = 3;
function int f();
  return 1;
endfunction

module top;
  int b = 5;
  function int f();
    return 2;
  endfunction
  initial begin
    $display("b %0d, $unit::b %0d", b, $unit::b);
    $display("f %0d, $unit::f %0d", f(), $unit::f());
    $unit::b = 8;
    $display("b %0d, $unit::b %0d", b, $unit::b);
  end
endmodule
