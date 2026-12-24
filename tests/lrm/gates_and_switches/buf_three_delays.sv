// 28.5: buf has at most two delays, unlike bufif1.
module top;
  wire o;
  logic a;
  buf #(1, 2, 3) g1 (o, a);
endmodule
