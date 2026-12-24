// 6.12.1, 6.11.2: infinity and NaN have no nearest integer. The result is x, which
// is 0 in a 2-state target.
module top;
  real         zero, inf, nan;
  integer      n;
  int          i;
  logic [99:0] w;
  initial begin
    zero = 0.0;
    inf = 1.0 / zero;
    nan = zero / zero;
    n = inf;
    i = inf;
    w = inf;
    $display("infinity %h %0d %h", n, i, w);
    n = nan;
    i = nan;
    w = nan;
    $display("NaN %h %0d %h", n, i, w);
  end
endmodule
