// 8.15: super cannot be chained to reach higher.
module t;
  class A;
    virtual function string f();
      return "A";
    endfunction
  endclass

  class B extends A;
    virtual function string f();
      return "B";
    endfunction
  endclass

  class C extends B;
    function string base_f();
      return super.super.f();
    endfunction
  endclass
endmodule
