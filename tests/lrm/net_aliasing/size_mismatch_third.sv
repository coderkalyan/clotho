// The size rule holds for each member of the list, not only the first two.
module top;
  wire [3:0] a, b;
  wire [4:0] c;
  alias a = b = c;
endmodule
