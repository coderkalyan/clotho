interface bus;
  logic x = 0;
endinterface

module sink (input logic a);
endmodule

module top;
  bus b();
  virtual bus v = b;

  sink s(.a(v.x));
endmodule
