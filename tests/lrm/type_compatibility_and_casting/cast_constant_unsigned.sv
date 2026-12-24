// A constant cast to a wider signed type extends an unsigned operand with zeros (6.24.1,
// 11.8.3), as the same cast does during simulation.
module top;
  localparam int A = int'(1'b1);
  localparam int B = int'(2'b11);
  localparam longint C = longint'(8'hFF);
  initial $display("%0d %0d %0d", A, B, C);
endmodule
