interface class I;
  pure virtual function int f(int a = 1);
endclass

class A implements I;
  virtual function int f(int a = 1);
    return a;
  endfunction
endclass

class B implements I; virtual function int f(int a = 2); return a; endfunction endclass

module top;
endmodule
