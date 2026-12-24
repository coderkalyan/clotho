// 9.2.2.2.2: always_comb shall not contain a fork that blocks (9.3.2), even one
// whose statements take no time.
module top;
  int a;
  always_comb fork $display("a=%0d", a); join_any
endmodule
