// 9.4.2: the edge is that of the expression's result, not of its operands.
module top;
  logic a = 0, b = 0;

  always @(posedge (a | b)) $display("posedge at %0d", $time);

  initial begin
    #1 a = 1;  // result rises
    #1 b = 1;  // b rises, result stays 1
    #1 a = 0;  // result stays 1
    #1 b = 0;  // result falls
    #1 b = 1;  // result rises
  end
endmodule
