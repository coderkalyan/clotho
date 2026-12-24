// 8.15, 8.23: super is relative to the class that contains the call, not to the class
// of the object, and calls that class's version of a virtual method; so does the name
// of a base class.
module t;
  class A;
    virtual function string f();
      return "A";
    endfunction
  endclass

  class B extends A;
    virtual function string f();
      return {super.f(), "B"};
    endfunction
  endclass

  class C extends B;
    virtual function string f();
      return {super.f(), "C"};
    endfunction
    function string base_f();
      return super.f();
    endfunction
    function string named_f();
      return A::f();
    endfunction
  endclass

  initial begin
    A a;
    C c;
    c = new;
    a = c;
    $display("chain %s", a.f());
    $display("from another method %s", c.base_f());
    $display("by class name %s", c.named_f());
  end
endmodule
