interface bus;
  int x = 0;
  modport mon (input x);
endinterface

module top;
  bus b();
  virtual bus.mon m = b;

  initial m.x = 1;
endmodule
