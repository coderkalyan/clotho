// 8.20: a final method shall not be overridden, even if neither method is virtual.
module t;
  class A;
    function :final string f4(); return "A"; endfunction
  endclass

  class B extends A;
    function string f4(); return "B"; endfunction
  endclass
endmodule
