// 24.3: a program shall not contain a module instance.
module sub;
endmodule

module top;
endmodule

program p;
  sub s1();
  initial #1;
endprogram
