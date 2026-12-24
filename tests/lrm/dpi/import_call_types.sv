// 35.5.5, 35.5.6, 35.6: calls of imports with int, longint and real arguments and results.
module t;
  import "DPI-C" function int abs(input int a);
  import "DPI-C" function longint llabs(input longint a);
  import "DPI-C" function real sqrt(input real x);
  import "DPI-C" function real ldexp(input real x, input int e);
  initial begin
    $display("int %0d", abs(-5));
    $display("longint %0d", llabs(-64'sd9000000000));
    $display("real %0.2f", sqrt(2.25));
    $display("mixed %0.2f", ldexp(0.75, 4));
    $display("nested %0d", abs(abs(-7) - 10));
  end
endmodule
