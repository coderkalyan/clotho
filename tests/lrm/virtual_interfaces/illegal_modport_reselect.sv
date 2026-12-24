interface bus;
  int x = 0;
  modport mon (input x);
  modport tap (input x);
endinterface

module top;
  bus b();
  virtual bus.tap t = b;
  virtual bus.mon m;

  initial m = t.mon;
endmodule
