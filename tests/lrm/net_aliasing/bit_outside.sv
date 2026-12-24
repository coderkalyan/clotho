// There is no net at a[5] to join b to.
module top;
  wire [3:0] a;
  wire b;
  alias a[5] = b;
endmodule
