// 8.14: members added by a subclass are hidden from a base class handle.
module t;
  class Base;
    int id = 1;
  endclass

  class Mid extends Base;
    int m = 2;
  endclass

  initial begin
    Base b;
    Mid exact;
    int n;
    exact = new;
    b = exact;
    n = b.m;
  end
endmodule
