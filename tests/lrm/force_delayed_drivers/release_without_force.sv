// A release with no force in effect leaves the update in flight alone: it is
// neither lost nor postponed.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  always @(v) $display("%0d v=%h", $time, v);
  initial begin
    a = 8'h11;
    #10 a = 8'h22;
    #2  release v;
    #10;
    // Never executed: makes v a variable that the design can force.
    if (a === 8'h00) force v = 8'hff;
    $finish;
  end
endmodule
