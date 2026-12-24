module top;
  int v = 3;

  interface class I;
    pure virtual function int f(int a = v);
  endclass
endmodule
