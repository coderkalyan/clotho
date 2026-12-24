// 9.2.2.2.2: "fork-join statements" covers all three forms of fork, so also the
// one that does not block. The clause leaves this open; it is a ruling.
module top;
  int a;
  always_comb fork $display("a=%0d", a); join_none
endmodule
