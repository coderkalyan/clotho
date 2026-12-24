// 27.4: a genvar is legal only in a loop scheme, so the block of loop i cannot read genvar j.
module top;
  genvar j;
  for (genvar i = 0; i < 2; i++) begin : g initial $display("%0d", j); end
endmodule
