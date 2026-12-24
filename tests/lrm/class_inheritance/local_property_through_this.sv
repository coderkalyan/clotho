// 8.18: this does not make a local property of the base class visible, and a name
// qualified by it is not looked up around the class.
module t;
  int hidden = 5;

  class Base;
    local int hidden = 1;
  endclass

  class Derived extends Base;
    function int get(); return this.hidden; endfunction
  endclass
endmodule
