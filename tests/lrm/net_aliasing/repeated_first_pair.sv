// A list specifies every pair of its members, not only each with the last.
module top;
  wire a, b, c;
  alias a = b = c; alias a = b;
endmodule
