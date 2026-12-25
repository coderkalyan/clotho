interface class A;
  pure virtual function string fa();
endclass

interface class B;
  pure virtual function string fb();
endclass

interface class J extends A, B;
  pure virtual function string fj();
endclass

class C implements J;
  virtual function string fj();
    return "fj";
  endfunction
  virtual function string fb();
    return "fb";
  endfunction
  virtual function string fa();
    return "fa";
  endfunction
endclass

module top;
  C c;
  J j;
  A a;
  B b;
  initial begin
    c = new;
    j = c;
    $display("J: %s %s %s", j.fa(), j.fb(), j.fj());
    a = j;
    b = j;
    $display("from J: %s %s", a.fa(), b.fb());
    a = c;
    b = c;
    $display("from C: %s %s", a.fa(), b.fb());
  end
endmodule
