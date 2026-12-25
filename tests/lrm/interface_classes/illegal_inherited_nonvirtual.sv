interface class I;
  pure virtual function int f();
endclass

class Base;
  function int f();
    return 1;
  endfunction
endclass

class C extends Base implements I; endclass

module top;
endmodule
