// 6.20.1: a parameter in a class body is local even when the class has no parameter port list.
module top;
  class C;
    parameter int P = 5;
  endclass
  C #(.P(6)) c;
endmodule
