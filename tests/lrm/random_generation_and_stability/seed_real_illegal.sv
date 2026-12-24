// 20.14.1: "The seed argument shall be an integral variable."
module t;
  real r = 5;
  int n;
  initial n = $random(r);
endmodule
