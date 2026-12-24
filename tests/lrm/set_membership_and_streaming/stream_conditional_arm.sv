// Ruling on 11.4.14: an arm of ?: is an operand in an expression, so an uncast stream is an error there.
module top;
  bit c;
  logic [31:0] w;
  logic [31:0] y;
  initial y = c ? {<<8{w}} : w;
endmodule
