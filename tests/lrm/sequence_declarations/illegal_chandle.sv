// 16.6: an expression shall not reference a chandle variable.
module top;
  bit clk;
  chandle h;

  cover property (@(posedge clk) h != null);
endmodule
