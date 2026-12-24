// 8.15, 8.17: super.new shall be the first executable statement of the constructor.
module t;
  class Base;
    int v;
    function new(int n);
      v = n;
    endfunction
  endclass

  class Derived extends Base;
    int d;
    function new(int a);
      d = a; super.new(a + 1);
    endfunction
  endclass
endmodule
