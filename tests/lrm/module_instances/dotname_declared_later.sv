// 23.3.2.3: the name shall be declared before the .name connection.
module top;
  show u(.d);
  logic [7:0] d = 8'hA1;
endmodule

module show(input logic [7:0] d);
endmodule
