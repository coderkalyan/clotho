// 8.17: an argument beside default shall not have the name of a superclass
// constructor argument.
module t;
  class Base;
    int x;
    function new(int a = 7);
      x = a;
    endfunction
  endclass

  class Derived extends Base;
    function new(int a, default); endfunction
  endclass
endmodule
