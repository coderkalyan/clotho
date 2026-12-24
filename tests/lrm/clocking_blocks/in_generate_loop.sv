`timescale 1ns/1ns
// A clocking block in a loop generate block has one copy for each iteration. Each samples
// its own element of a fixed-size array.
module top;
  bit clk = 0;
  int data[2] = '{10, 20};

  for (genvar i = 0; i < 2; i++) begin : g
    clocking cb @(posedge clk);
      input v = data[i];
    endclocking
  end

  initial begin
    #10 clk = 1;
    #1 $display("%0d %0d", g[0].cb.v, g[1].cb.v);
  end
endmodule
