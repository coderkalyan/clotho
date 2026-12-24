// Disabling a deferred assertion cancels its pending reports and no others, although
// the assertion statement itself has finished (16.4.4).
module top;
  initial begin : p
    #5;
    a1: assert #0 (1'b0) else $display("a1 failed");
    a2: assert #0 (1'b0) else $display("a2 failed");
    disable a1;
    #1 $display("done");
  end
endmodule
