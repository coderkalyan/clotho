// 24.3 (Syntax 24-1), 23.11: a bind directive is not a program item.
module leaf;
endmodule

module extra;
endmodule

module top;
  leaf l1();
endmodule

program p;
  bind leaf extra x1();
  initial #1;
endprogram
