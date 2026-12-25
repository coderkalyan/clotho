// 6.20.7, 20.6.3: $isunbounded tells whether a parameter is $, typed or not.
module top;
  parameter r = $;
  parameter int s = $;
  parameter int n = 5;
  initial $display("%b %b %b", $isunbounded(r), $isunbounded(s), $isunbounded(n));
endmodule
