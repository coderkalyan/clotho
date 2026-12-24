// 8.13: a class cannot be its own superclass, which a forward declaration could make it.
typedef class B; class A extends B; endclass class B extends A; endclass
module t;
endmodule
