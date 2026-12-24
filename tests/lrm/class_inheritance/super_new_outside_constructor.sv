// 8.15: super.new is a statement of the constructor, not of another method.
module t;
  class Base;
    int v;
    function new(int n);
      v = n;
    endfunction
  endclass

  class Derived extends Base;
    function new(int a);
      super.new(a);
    endfunction
    function void f(); super.new(1); endfunction
  endclass
endmodule
