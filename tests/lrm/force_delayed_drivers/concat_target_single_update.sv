// A concatenation target has one scheduled update for the whole right-hand
// side. A later change in the bits for the forced variable replaces the update
// in flight, so the unforced variable changes 5 after the second change.
module top;
  logic [7:0] ahi, alo;
  logic [7:0] hi, lo;
  assign #5 {hi, lo} = {ahi, alo};
  always @(lo) $display("%0d lo=%h", $time, lo);
  initial begin
    ahi = 8'h01;
    alo = 8'h02;
    #10 force hi = 8'hff;
    #10 alo = 8'h22;
    #2  ahi = 8'h11;
    #18 $finish;
  end
endmodule
