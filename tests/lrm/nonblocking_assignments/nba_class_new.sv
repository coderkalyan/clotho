// 10.4.2, Syntax 10-3: a class new is a source of blocking assignments only.
module top;
  class C;
    int x;
  endclass

  C p;

  initial begin
    p <= new;
  end
endmodule
