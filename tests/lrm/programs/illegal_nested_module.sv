// 24.3: a program shall not contain a module declaration.
module top;
endmodule

program p;
  module inner; endmodule
  initial #1;
endprogram
