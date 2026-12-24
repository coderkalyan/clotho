interface class I;
  pure virtual function I me();
endclass

interface class J extends I;
  pure virtual function string name();
endclass

class A implements J;
  virtual function J me();
    return this;
  endfunction
  virtual function string name();
    return "A";
  endfunction
endclass

module top;
  A a;
  I i, r;
  J j;
  initial begin
    a = new;
    i = a;
    r = i.me();
    $display("through I, same object: %0d", r == i);
    j = a.me();
    $display("through A: %s", j.name());
  end
endmodule
