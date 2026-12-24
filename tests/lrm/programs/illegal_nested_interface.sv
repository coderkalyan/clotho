// 24.3: a program shall not contain an interface declaration.
module top;
endmodule

program p;
  interface inner; endinterface
  initial #1;
endprogram
