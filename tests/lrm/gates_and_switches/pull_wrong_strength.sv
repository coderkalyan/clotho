// 28.3.2: a single strength on a pullup must be a strength1.
module top;
  wire a;
  pullup (strong0) u1 (a);
endmodule
