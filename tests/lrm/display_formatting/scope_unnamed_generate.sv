// %m prints an unnamed generate block by its external name, genblk and the
// number of the generate construct.
module top;
  if (1) begin
    initial #1 $display("%m");
  end
  for (genvar i = 0; i < 2; i++) begin
    initial #(i + 2) $display("%m");
  end
endmodule
