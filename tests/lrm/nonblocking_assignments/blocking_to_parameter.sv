// 10.4: the left-hand side of a procedural assignment shall be a variable.
module top;
  localparam int P = 3;

  initial begin
    P = 4;
  end
endmodule
