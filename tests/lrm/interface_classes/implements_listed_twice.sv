interface class I;
  pure virtual function int f();
endclass

class C implements I, I;
  virtual function int f();
    return 31;
  endfunction
endclass

module top;
  C c;
  I i;
  initial begin
    c = new;
    i = c;
    $display("%0d", i.f());
  end
endmodule
