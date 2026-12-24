// 8.17: default shall appear no more than once. The superclass constructor has no
// arguments, so that no argument name is repeated.
module t;
  class Base;
    function new();
    endfunction
  endclass

  class Derived extends Base;
    function new(default, default); endfunction
  endclass
endmodule
