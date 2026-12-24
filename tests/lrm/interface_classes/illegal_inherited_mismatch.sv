interface class I;
  pure virtual function int f(string a);
endclass

class Base;
  virtual function int f(int a);
    return a;
  endfunction
endclass

class C extends Base implements I; endclass

module top;
endmodule
