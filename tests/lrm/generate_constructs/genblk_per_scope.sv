// 27.6: numbering starts at 1 in each scope, and a bare if in a loop is a block inside the loop's.
module top;
  genvar i;
  for (i = 0; i < 1; i++) begin : g1
    if (1) begin
      initial begin : p
        #1 $display("%m");
      end
    end
  end
  for (i = 0; i < 1; i++)
    if (1) begin
      initial begin : p
        #2 $display("%m");
      end
    end
endmodule
