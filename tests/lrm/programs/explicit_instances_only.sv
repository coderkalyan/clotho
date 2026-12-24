// 24.3: a program that is explicitly instantiated is not also implicitly
// instantiated, whether it is nested or declared at the top level.
module top;
  program nested;
    initial #1 $display("%m");
  endprogram
  nested u1();
  t u2();
endmodule

program t;
  initial #2 $display("%m");
endprogram
