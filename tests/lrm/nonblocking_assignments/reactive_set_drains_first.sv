// 4.5: once the reactive regions are being processed, design processes they wake wait
// until those regions, Re-Inactive included, are empty.
module top;
  logic x = 1'b0;
  logic y = 1'b0;

  always @(x) y = x;

  program p;
    initial begin
      #1 x = 1'b1;
      #0;
      #0 $display("after #0 x=%b y=%b", x, y);
      #1 $display("later x=%b y=%b", x, y);
    end
  endprogram
endmodule
