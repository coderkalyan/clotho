// Selecting from an empty result reads a nonexistent entry: x for a 4-state element (7.12, 7.10.1).
module top;
  logic [3:0] q[$] = '{4'd1, 4'd2};
  initial $display("%b", q.find_first(x) with (x > 4'd9)[0]);
endmodule
