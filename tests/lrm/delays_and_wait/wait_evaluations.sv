// 9.4.3, 15.5.3: the condition is evaluated when the wait is reached, and again only
// on a change to one of its operands. clk is not one of them.
`timescale 1ns/1ns
module top;
  logic clk = 0, done = 0;
  function automatic logic ready(logic d);
    $display("%0d eval d=%0d", $time, d);
    return d;
  endfunction
  always @(posedge clk) begin
    wait (ready(done));
    $display("%0d passed", $time);
  end
  initial begin
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
    #1 done = 1;
  end
endmodule
