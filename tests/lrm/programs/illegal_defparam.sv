// 24.3 (Syntax 24-1): a defparam statement is not a program item.
module leaf #(parameter int P = 1);
endmodule

module top;
  leaf l1();
endmodule

program p;
  defparam top.l1.P = 3;
  initial #1;
endprogram
