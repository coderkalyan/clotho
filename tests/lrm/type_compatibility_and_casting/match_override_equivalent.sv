// An override whose argument type is equivalent but not matching is illegal.
module top;
  class Base;
    virtual function int f(byte x);
      return 1;
    endfunction
  endclass
  class Derived extends Base;
    virtual function int f(bit signed [0:7] x);
      return 2;
    endfunction
  endclass
  initial $display("done");
endmodule
