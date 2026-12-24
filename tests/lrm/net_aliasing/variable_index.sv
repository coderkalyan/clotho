// A select in an alias shall be constant.
module top;
  wire [3:0] bus;
  wire a;
  int i = 0;
  alias a = bus[i];
endmodule
