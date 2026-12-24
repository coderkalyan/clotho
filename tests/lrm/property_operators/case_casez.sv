// 16.12.16, Syntax 16-17: a property has case, but not casez or casex.
module case_casez;
  logic clk, b, c;
  logic [1:0] a;
  assert property (@(posedge clk) casez (a) 2'b1?: b; default: c; endcase);
endmodule
