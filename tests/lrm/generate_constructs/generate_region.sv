// 27.3: a generate region is optional text: it is no scope and does not restart the numbering.
module top;
  generate
    int v = 3;
    if (1) begin : g
      int w = 4;
    end
  endgenerate
  if (1) begin
    initial begin : p
      $display("%m");
    end
  end
  generate
  endgenerate
  initial #1 $display("%0d %0d", v, g.w);
endmodule
