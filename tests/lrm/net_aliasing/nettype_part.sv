// A net of a user-defined nettype is atomic, so no part of it is aliased.
module top;
  nettype logic [7:0] n_t;
  n_t a, b;
  alias a[3:0] = b[3:0];
endmodule
