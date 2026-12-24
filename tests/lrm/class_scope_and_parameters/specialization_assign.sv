// 8.25: objects of different specializations are not interchangeable.
class C #(int p = 1);
  int v;
endclass

module t;
  C #(4) a;
  C #(8) b;
  initial begin
    b = new;
    a = b;
  end
endmodule
