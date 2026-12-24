interface bus;
  logic x = 0;
endinterface

interface wrap (bus b);
  logic y = 0;
endinterface

module top;
  bus b();
  wrap w(b);
  virtual wrap v;
endmodule
