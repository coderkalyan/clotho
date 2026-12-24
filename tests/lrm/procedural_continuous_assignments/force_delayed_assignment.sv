// 10.6.2, 10.3.3: an update of a variable that the delay of its continuous assignment holds
// back does not show if it matures during a force. The LRM does not say whether the
// reevaluation after the release waits for the delay, so the value is read after it.
module top;
  logic a = 1'b0;
  logic v;

  assign #5 v = a;

  initial begin
    #20 a = 1'b1;       // 20: v is to become 1 at 25.
    #2 force v = 1'bz;  // 22
    #6 $display("variable forced over a pending change: %b", v);
    #2 release v;       // 30
    #8 $display("variable released: %b", v);
  end
endmodule
