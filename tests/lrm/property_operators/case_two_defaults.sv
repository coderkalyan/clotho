// 16.12.16: a case shall not have more than one default.
module case_two_defaults;
  logic clk, a, b, c;
  assert property (@(posedge clk) case (a) 1'b0: b; default: b; default: c; endcase);
endmodule
