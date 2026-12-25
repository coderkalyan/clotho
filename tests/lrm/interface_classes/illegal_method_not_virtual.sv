interface class I;
  pure virtual function int f();
endclass

class C implements I; function int f(); return 1; endfunction endclass

module top;
endmodule
