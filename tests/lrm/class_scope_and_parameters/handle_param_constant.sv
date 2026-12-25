// 8.25.1: a local parameter read through a handle is not a constant expression.
class C #(int p = 1);
  parameter int q = 5;
endclass

module t;
  C obj = new;
  bit arr [obj.q];
endmodule
