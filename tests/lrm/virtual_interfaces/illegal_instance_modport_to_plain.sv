interface bus;
  int x = 0;
  modport mon (input x);
endinterface

module top;
  bus b();
  virtual bus v;

  initial v = b.mon;
endmodule
