// 8.24: outside the containing class is not the scope of a nested class declaration.
class Outer; class Inner; extern function int f(); endclass endclass function int Outer::Inner::f(); return 1; endfunction
module t;
endmodule
