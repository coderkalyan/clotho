interface bus;
  logic x = 0;
endinterface

module top;
  bus b();
  virtual bus v = b;
  wire w;

  assign w = v.x;
endmodule
