// 16.12.16, Syntax 16-17: a case has at least one item.
module case_no_items;
  logic clk, a;
  assert property (@(posedge clk) case (a) endcase);
endmodule
