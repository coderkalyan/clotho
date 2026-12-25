// 9.4.2: the LSB of a [0:3] vector is bit 3, not bit 0.
module top;
  logic [0:3] v = 4'b0000;

  always @(posedge v) $display("posedge at %0d", $time);
  always @(negedge v) $display("negedge at %0d", $time);

  initial begin
    #1 v = 4'b1000;  // v[0] rises
    #1 v = 4'b1001;  // v[3] rises
    #1 v = 4'b0001;  // v[0] falls
    #1 v = 4'b1000;  // v[3] falls
  end
endmodule
