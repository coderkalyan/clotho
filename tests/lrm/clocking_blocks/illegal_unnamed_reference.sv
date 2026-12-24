// A declaration in an unnamed clocking block cannot be referenced.
module top;
  bit clk = 0;
  int y = 2;

  default clocking @(posedge clk);
    input x = y;
  endclocking

  initial begin
    #10 clk = 1;
    #1 $display("x %0d", x);
  end
endmodule
