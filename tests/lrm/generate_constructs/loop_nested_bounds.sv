// 27.4: an inner loop's scheme is evaluated in each instance of the outer block.
module top;
  for (genvar i = 0; i < 3; i++) begin : g
    genvar j;
    for (j = i; j < 3; j++) begin : h
      initial #(10 * i + j) $display("%0d %0d", i, j);
    end
  end
endmodule
