// An unpacked array is not aliased to a vector, even of as many bits.
module top;
  wire a [0:1];
  wire [1:0] v;
  alias a = v;
endmodule
