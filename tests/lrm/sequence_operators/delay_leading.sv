// A delay in front of a sequence counts from the tick where the attempt begins.
// a at tick 1 would need an attempt that began before the first tick.
module top;
  bit clk, a;
  int tick;
  localparam bit [0:4] A = 5'b01010;

  cover property (@(posedge clk) ##2 a) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
