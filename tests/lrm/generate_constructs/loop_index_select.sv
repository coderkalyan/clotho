// 27.4: the loop index can be used wherever an integer parameter can, including in a bit-select.
module top;
  for (genvar i = 0; i < 4; i++) begin : g
    if (i[0] == 1'b1)
      initial #(i) $display("%0d odd", i);
  end
endmodule
