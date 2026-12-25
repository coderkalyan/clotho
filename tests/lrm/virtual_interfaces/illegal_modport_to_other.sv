interface bus;
  int x = 0;
  modport mon (input x);
  modport tap (input x);
endinterface

module top;
  virtual bus.mon m;
  virtual bus.tap t;

  initial t = m;
endmodule
