interface bus;
  int x = 0;
  modport mon (input x);
endinterface

module top;
  virtual bus v;
  virtual bus.mon m;
  bit r;

  initial r = (m == v);
endmodule
