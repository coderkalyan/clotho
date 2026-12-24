// 8.18: a local property is not visible within a subclass.
module t;
  class Base;
    local int hidden = 1;
  endclass

  class Derived extends Base;
    function int get(); return hidden; endfunction
  endclass
endmodule
