// A list specifies every pair of its members, so also a = c.
module top;
  wire a, b, c;
  alias a = b = c; alias a = c;
endmodule
