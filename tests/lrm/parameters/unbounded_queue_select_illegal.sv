// 6.20.7: a parameter that is $ is not permitted in a queue select.
module top;
  parameter int P = $;
  int q [$] = '{1, 2, 3};
  initial $display("%0d", q[P]);
endmodule
