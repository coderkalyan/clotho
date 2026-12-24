// 9.4.2: an event on a clocking block input is a change of the sampled value,
// so it comes with the clock, and what happens between samples is not seen.
module top;
  logic clk = 0, d = 0;

  clocking cb @(posedge clk);
    input d;
  endclocking

  initial #7 forever @(cb.d) $display("change at %0d", $time);

  initial begin
    #5 clk = 1;  // t=5, samples 0
    #5 clk = 0;
    #2 d = 1;    // t=12
    #3 clk = 1;  // t=15, samples 1
    #5 clk = 0;
    #2 d = 0;    // t=22
    #1 d = 1;    // t=23
    #2 clk = 1;  // t=25, samples 1
    #5 clk = 0;
    #2 d = 0;    // t=32
    #3 clk = 1;  // t=35, samples 0
  end
endmodule
