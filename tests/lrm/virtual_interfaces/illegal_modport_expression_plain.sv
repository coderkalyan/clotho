interface bus;
  logic [7:0] r = 8'h00;
  modport low (output .P(r[3:0]));
endinterface

module top;
  bus b();
  virtual bus v = b;

  initial v.P = 1;
endmodule
