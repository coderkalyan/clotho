// LRM 9.4.2, 9.4.5, 15.5.1: the function in an event control changes `s` and then returns the value
// that the control waits for. The update that waits for `s` is created first, whatever the order
// of the statements, and so performed first (4.6 b, 10.4.2).
module top;
  logic clk = 0;
  int s = 0, x = 0, y = 0, z = 0;

  function automatic logic f(logic c);
    s = s + 1;
    return c;
  endfunction

  initial begin
    x <= @(f(clk)) 1;
    x <= @(s) 2;
    y <= @(s) 2;
    y <= @(f(clk)) 1;
    #1 clk = 1;
    #1 $display("%0d %0d", x, y);
  end
endmodule
