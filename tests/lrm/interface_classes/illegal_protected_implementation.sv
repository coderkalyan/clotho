interface class I;
  pure virtual function int f();
endclass

class C implements I; protected virtual function int f(); return 1; endfunction endclass

module top;
endmodule
