interface class A;
endclass

interface class B;
  pure virtual function string f();
endclass

class HasMethodOnly implements A;
  virtual function string f();
    return "HasMethodOnly";
  endfunction
endclass

class D implements B;
  virtual function string f();
    return "D";
  endfunction
endclass

module top;
  HasMethodOnly c;
  D d;
  A a;
  B b;
  int ok;
  initial begin
    c = new;
    d = new;
    a = c;
    b = d;
    ok = $cast(b, a);
    $display("%0d %s", ok, b.f());
  end
endmodule
