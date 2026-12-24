// An alias has no direction, so the second one repeats the first.
module top;
  wire a, b;
  alias a = b; alias b = a;
endmodule
