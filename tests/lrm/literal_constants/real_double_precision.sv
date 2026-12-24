// 5.7.2: a real literal is an IEEE 754 double.
module t;
  initial $display("%h", $realtobits(0.1));
endmodule
