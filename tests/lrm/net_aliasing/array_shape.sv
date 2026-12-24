// The shapes of two arrays shall match: 4 by 2 bits is not 2 by 4 bits.
module top;
  wire [1:0] a [0:3];
  wire [3:0] b [0:1];
  alias a = b;
endmodule
