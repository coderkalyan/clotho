// A streaming concatenation is a variable_lvalue but not a net_lvalue.
module top;
  wire [7:0] a, b;
  alias a = {<<4{b}};
endmodule
