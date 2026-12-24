// 6.18, 8.27: a definition in an enclosing scope does not resolve a forward declaration.
class K;
endclass

module t;
  typedef class K;
endmodule
