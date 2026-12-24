// 27.2: a generate block may not contain a specify block.
module top(input a, output y);
  buf b(y, a);
  if (1) begin : g specify (a => y) = 1; endspecify end
endmodule
