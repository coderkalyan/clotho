interface bus;
  wire w;
endinterface

module top;
  bus b();
  virtual bus v = b;

  initial v.w = 1;
endmodule
