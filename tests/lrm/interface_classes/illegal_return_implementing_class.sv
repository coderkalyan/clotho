interface class I;
  pure virtual function I me();
endclass

class B implements I; virtual function B me(); return this; endfunction endclass

module top;
endmodule
