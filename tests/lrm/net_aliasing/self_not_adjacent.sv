// A signal meets itself in a list even with another member between.
module top;
  wire a, b;
  alias a = b = a;
endmodule
