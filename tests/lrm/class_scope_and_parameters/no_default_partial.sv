// 8.25: every specialization overrides all the parameters that have no default.
class D #(int a, int b);
  int v;
endclass

module t;
  D #(1) obj;
endmodule
