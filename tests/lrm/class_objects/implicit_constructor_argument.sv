// 8.7: the implicit constructor of a class without a base takes no arguments.
class C;
  int x;
endclass

module top;
  C c;
  initial begin
    c = new(5);
  end
endmodule
