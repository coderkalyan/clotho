// Disabling a fork that the parent has already left ends the branches that still run;
// the parent, here the one that disables it, goes on (9.6.2, 9.6.3).
module top;
  initial begin
    fork : f
      #5;
      #20 $display("slow branch finished");
    join_any
    $display("joined at %0d", $time);
    disable f;
    #30 $display("done at %0d", $time);
  end
endmodule
