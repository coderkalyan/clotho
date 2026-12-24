`timescale 1ns/1ns
// An edge skew that names the clock's own edge means the clocking event itself and acts like
// #0. With a delay it acts like that delay alone.
module top;
  bit clk = 0;
  int count = 0;
  int a = 0;
  bit o = 0;

  clocking cb @(posedge clk);
    input posedge a;
    input posedge #1 delayed = count;
    output posedge o;
  endclocking

  // count is the current time.
  initial repeat (50) #1 count++;

  // Rises at 10, 30 and 50; falls at 20 and 40.
  initial repeat (5) #10 clk = !clk;

  // 1 from the edge at 10, 2 from the edge at 30.
  always @(posedge clk) a <= a + 1;

  initial begin
    repeat (2) @(cb);
    $display("input %0d", cb.a);
    $display("input with delay %0d", cb.delayed);
    cb.o <= 1;
  end

  always @(o) $display("output driven at %0d", $time);
endmodule
