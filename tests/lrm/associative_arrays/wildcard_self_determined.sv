// 7.8.1: a wildcard index expression is self-determined, so an 8-bit sum wraps.
module top;
  int a[*];
  bit [7:0] x, y;
  initial begin
    x = 200;
    y = 100;
    a[44] = 1;
    a[300] = 2;
    $display("%0d", a[x + y]);
  end
endmodule
