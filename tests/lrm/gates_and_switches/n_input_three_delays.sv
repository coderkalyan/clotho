// 28.4: a multiple input gate has at most two delays.
module top;
  wire o;
  logic a, b;
  and #(1, 2, 3) g1 (o, a, b);
endmodule
