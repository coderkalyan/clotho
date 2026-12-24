// 8.15: super also reaches a member that the base class itself inherits.
module t;
  class A;
    int n = 4;
    virtual function string f();
      return "A";
    endfunction
  endclass

  class B extends A;
    int other = 5;
  endclass

  class C extends B;
    int n = 9;
    virtual function string f();
      return {"C>", super.f()};
    endfunction
    function int base_n();
      return super.n;
    endfunction
  endclass

  initial begin
    C c;
    c = new;
    $display("method %s", c.f());
    $display("property %0d", c.base_n());
  end
endmodule
