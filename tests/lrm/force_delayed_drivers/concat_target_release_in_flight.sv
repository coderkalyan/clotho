// One variable of a concatenation target is released while an update for both
// is in flight. It returns to its delivered bits, and the release does not
// bring the update forward for the other variable.
module top;
  logic [15:0] a;
  logic [7:0] hi, lo;
  assign #5 {hi, lo} = a;
  initial begin
    a = 16'h0102;
    #10 force hi = 8'hff;
    #10 a = 16'h1122;
    #2  release hi;
    #1  $display("%0d %h %h", $time, hi, lo);
    #3  $display("%0d %h %h", $time, hi, lo);
    $finish;
  end
endmodule
