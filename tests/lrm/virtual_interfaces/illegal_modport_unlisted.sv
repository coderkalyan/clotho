interface bus;
  int x = 0;
  int y = 0;
  modport mon (input x);
endinterface

module top;
  bus b();
  virtual bus.mon m = b;

  initial $display("%0d", m.y);
endmodule
