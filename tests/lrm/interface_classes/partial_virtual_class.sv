interface class I;
  pure virtual function string fa();
  pure virtual function string fb();
endclass

virtual class A implements I;
  virtual function string fa();
    return "A.fa";
  endfunction
  pure virtual function string fb();
endclass

class B extends A;
  virtual function string fb();
    return "B.fb";
  endfunction
endclass

module top;
  B b;
  I i;
  initial begin
    b = new;
    i = b;
    $display("%s %s", i.fa(), i.fb());
  end
endmodule
