// A continuous assignment takes its delay before the target, never after the equals sign.
module t;
  logic a;
  wire y;
  assign y = #5 a;
endmodule
