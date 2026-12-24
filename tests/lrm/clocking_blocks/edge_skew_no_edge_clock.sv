`timescale 1ns/1ns
// An edge skew is also legal when the clocking event names no edge. At a falling edge,
// negedge means that edge; at a rising edge it means the neighbouring falling edge.
module top;
  bit clk = 0;
  int count = 0;
  bit o = 0;

  clocking cb @(clk);
    default input #1step output negedge;
    input negedge count;
    output o;
  endclocking

  // count is the current time.
  initial repeat (60) #1 count++;

  // Rises at 10, 30 and 50; falls at 20, 40 and 60.
  initial repeat (6) #10 clk = !clk;

  initial begin
    #21 $display("input at fall: %0d", cb.count);
    #10 $display("input at rise: %0d", cb.count);
  end

  initial begin
    @(cb) cb.o <= 1;     // at 10, a rising edge
    repeat (3) @(cb);
    cb.o <= 0;           // at 40, a falling edge
  end

  always @(o) $display("output %0d driven at %0d", o, $time);
endmodule
