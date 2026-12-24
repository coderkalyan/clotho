// 11.3.2: ** associates left to right.
module test;
  int a = 2, b = 3, c = 2;
  initial $display("2 ** 3 ** 2 = %0d", a ** b ** c);
endmodule
