// 8.7: constructor arguments follow the conventions of any subroutine call, so
// an output argument is copied to the caller.
class C;
  int x;
  function new(int x, output int doubled);
    this.x = x;
    doubled = 2 * x;
  endfunction
endclass

module top;
  C c;
  int got = 1;
  initial begin
    c = new(21, got);
    $display("%0d %0d", c.x, got);
  end
endmodule
