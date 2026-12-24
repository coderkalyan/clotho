`timescale 1ns/1ns
// With "output negedge" the drive takes effect on the next falling edge of the clock.
module top;
  bit clk = 0;
  bit o = 0;

  clocking cb @(posedge clk);
    default input #1step output negedge;
    output o;
  endclocking

  initial begin
    #10 clk = 1;
    #7  clk = 0;
    #13 clk = 1;
  end

  initial begin
    @(cb) cb.o <= 1;
    @(o) $display("o changed at %0d", $time);
  end
endmodule
