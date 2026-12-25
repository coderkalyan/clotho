// With `default_nettype none an alias cannot declare a net.
`default_nettype none
module top;
  wire a;
  alias a = n;
endmodule
