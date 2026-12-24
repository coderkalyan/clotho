// An alias is repeated even if the second one stands in a generate block.
module top;
  wire a, b;
  alias a = b; if (1) alias a = b;
endmodule
