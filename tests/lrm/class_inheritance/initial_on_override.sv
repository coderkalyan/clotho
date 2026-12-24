// 8.20: a method specified initial shall not override a virtual method, with or
// without the virtual keyword of its own.
module t;
  class Base;
    virtual function string f2(); return "Base"; endfunction
  endclass

  class A extends Base;
    function :initial string f2(); return "A"; endfunction
  endclass
endmodule
