// 28.3.2: the strength specification precedes the delay specification.
module top;
  wire o;
  logic a, b;
  and #3 (pull1, pull0) g1 (o, a, b);
endmodule
