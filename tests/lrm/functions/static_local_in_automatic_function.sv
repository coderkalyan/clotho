// 13.4.2, 6.21: a variable of an automatic function declared static is
// initialized once and shared by all calls, recursive ones included.
module top;
  function automatic int f(int depth);
    static int n = 10;
    n++;
    if (depth > 0) void'(f(depth - 1));
    return n;
  endfunction

  initial begin
    $display("%0d", f(2));
    $display("%0d", f(0));
  end
endmodule
