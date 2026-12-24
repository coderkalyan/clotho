interface bus;
  wire w;
endinterface

module top;
  bus b();
  virtual bus v = b;
  logic s = 0;

  assign v.w = s;
endmodule
