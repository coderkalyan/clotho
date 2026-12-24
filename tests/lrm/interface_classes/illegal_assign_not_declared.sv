interface class I;
  pure virtual function int f();
endclass

class C;
  virtual function int f();
    return 1;
  endfunction
endclass

module top;
  C c;
  I i;
  initial begin
    c = new;
    i = c;
  end
endmodule
