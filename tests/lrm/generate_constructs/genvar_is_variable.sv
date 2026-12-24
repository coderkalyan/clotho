// 27.4: the loop index shall be declared by a genvar declaration, not as a variable.
module top;
  integer i;
  for (i = 0; i < 2; i = i + 1) begin : g end
endmodule
