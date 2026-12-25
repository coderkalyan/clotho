// A sign cast yields a vector [n-1:0] of bit or logic, whatever the bounds or structure of its operand.
module top;
  typedef struct packed {logic [3:0] a, b;} pair_t;
  bit [0:7] ascending;
  byte b;
  pair_t p;
  localparam bit to_signed = type(signed'(ascending)) == type(byte);
  localparam bit to_unsigned = type(unsigned'(b)) == type(bit [7:0]);
  localparam bit from_struct = type(signed'(p)) == type(logic signed [7:0]);
  initial $display("%b %b %b", to_signed, to_unsigned, from_struct);
endmodule
