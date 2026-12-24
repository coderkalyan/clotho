// 27.5: direct nesting never applies to a loop, so a loop in a bare if branch is one level down.
module top;
  if (1)
    for (genvar i = 0; i < 1; i++) begin : g
      initial begin : p
        $display("%m");
      end
    end
endmodule
