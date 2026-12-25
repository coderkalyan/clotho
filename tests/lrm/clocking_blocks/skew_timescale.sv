// A skew number is in the time unit of its own scope and a time literal keeps its unit. A
// step is the smallest precision of the design, here that of the child: 100 ps.
`timescale 1ns/100ps
module child(input logic clk, input integer count);
  int fine = 1;
  bit o = 0;

  clocking cb @(posedge clk);
    input #3 count;
    output #1step o;
  endclocking

  initial #99.5 fine = 2;

  initial begin
    @(cb) cb.o <= 1;
    @(o) $display("child step output at %0.1f", $realtime);
  end
endmodule

`timescale 10ns/1ns
module top;
  bit clk = 0;
  bit o = 0;
  int count = 0;

  clocking cb @(posedge clk);
    input #3 number = count;
    input #3ns literal = count;
    input #1step fine = c.fine;
    output #3 o;
  endclocking

  child c(clk, count);

  // count is the time in ns; the clock rises at 100 ns.
  initial repeat (100) #1ns count++;

  initial begin
    #10 clk = 1;
    #1;
    $display("top number %0d", cb.number);
    $display("top literal %0d", cb.literal);
    $display("top step %0d", cb.fine);
    $display("child number %0d", c.cb.count);
  end

  initial begin
    @(cb) cb.o <= 1;
    @(o) $display("top output at %0d", $time);
  end
endmodule
