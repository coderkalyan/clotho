interface bus;
  logic x = 0;
endinterface

module top;
  bus b();
  virtual bus v;

  initial v = 0;
endmodule
