// 8.18: super does not make a local method of the base class visible.
module t;
  class Base;
    local function int hidden_f(); return 10; endfunction
  endclass

  class Derived extends Base;
    function int call(); return super.hidden_f(); endfunction
  endclass
endmodule
