// 10.4: the left-hand side of a procedural assignment shall be a variable.
module top;
  wire w;

  initial begin
    w = 1'b1;
  end
endmodule
