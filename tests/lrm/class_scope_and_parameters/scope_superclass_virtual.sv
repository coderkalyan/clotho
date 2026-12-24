// 8.23: a superclass name before :: selects that class's version of a virtual method.
class A;
  virtual function string vm();
    return "A";
  endfunction
endclass

class B extends A;
  virtual function string vm();
    return "B";
  endfunction
endclass

class D extends B;
  virtual function string vm();
    return "D";
  endfunction
  function void show();
    $display("A:: %s", A::vm());
    $display("B:: %s", B::vm());
    $display("unqualified %s", vm());
  endfunction
endclass

module t;
  D d = new;
  initial d.show();
endmodule
