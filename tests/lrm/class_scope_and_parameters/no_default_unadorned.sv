// 8.25: a class with a parameter that has no default has no default specialization.
class D #(int p);
  int v;
endclass

module t;
  D obj;
endmodule
