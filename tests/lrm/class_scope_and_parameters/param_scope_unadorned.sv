// 8.25.1: outside the class, the unadorned name cannot prefix ::.
class C #(int p = 1);
endclass

module t;
  int x = C::p;
endmodule
