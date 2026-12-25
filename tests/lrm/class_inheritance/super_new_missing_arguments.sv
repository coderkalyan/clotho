// 8.17: a superclass constructor that requires arguments must be given them; the
// inserted super.new() has none.
module t;
  class Base;
    int v;
    function new(int n);
      v = n;
    endfunction
  endclass

  class Third extends Base; function new(); endfunction endclass
endmodule
