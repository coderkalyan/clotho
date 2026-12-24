// 8.17: super.new(default) needs default in the constructor's argument list.
module t;
  class Base;
    int x;
    function new(int a = 7);
      x = a;
    endfunction
  endclass

  class Derived extends Base;
    function new(); super.new(default); endfunction
  endclass
endmodule
