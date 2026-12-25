// 16.14: each instance of a module has its own attempts of an assertion.
module sub(input logic clk, input logic a, input logic b);
  ap: assert property (@(posedge clk) a |=> b) else $display("%0d %m", $time);
endmodule

module top;
  bit clk, a0, b0, a1, b1;

  sub u0(clk, a0, b0);
  sub u1(clk, a1, b1);

  task tick(bit va0, bit vb0, bit va1, bit vb1);
    a0 = va0; b0 = vb0; a1 = va1; b1 = vb1;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(1, 0, 1, 0);
    tick(0, 0, 1, 1);  // u0 fails
    tick(0, 0, 0, 0);  // u1 fails
  end
endmodule
