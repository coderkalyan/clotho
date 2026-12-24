// A replication is not a net_lvalue.
module top;
  wire [3:0] bus;
  wire a;
  alias bus = {4{a}};
endmodule
