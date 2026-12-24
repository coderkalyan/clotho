// A part-select that is only partly outside the vector is an error too.
module top;
  wire [3:0] a;
  wire [3:0] b;
  alias a[5:2] = b;
endmodule
