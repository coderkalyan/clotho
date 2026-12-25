// A size cast yields a vector [n-1:0] of bit or logic, following the state and sign of its operand.
module top;
  bit [0:3] b;
  bit signed [3:0] s;
  logic [3:0] l;
  localparam bit two_state = type(8'(b)) == type(bit [7:0]);
  localparam bit two_state_signed = type(8'(s)) == type(bit signed [7:0]);
  localparam bit four_state = type(8'(l)) == type(logic [7:0]);
  initial $display("%b %b %b", two_state, two_state_signed, four_state);
endmodule
