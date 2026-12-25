// Only one bit is aliased to itself: v[0] meets v[0].
module top;
  wire [3:0] v;
  wire [2:0] n;
  alias v = {n, v[0]};
endmodule
