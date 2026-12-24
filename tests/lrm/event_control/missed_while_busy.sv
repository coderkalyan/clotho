// 9.4.2: an edge that occurs during a delay in the body neither ends the delay
// nor is remembered for the next wait.
module top;
  logic s = 0;

  always @(posedge s) begin
    $display("posedge at %0d", $time);
    #5 $display("delay ended at %0d", $time);
  end

  initial begin
    #1 s = 1;  // t=1, seen; the process is busy until 6
    #1 s = 0;
    #1 s = 1;  // t=3, missed
    #1 s = 0;
    #6 s = 1;  // t=10, seen
  end
endmodule
