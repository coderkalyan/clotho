interface bus;
  int x = 0;
endinterface

interface lookalike;
  int x = 0;
endinterface

module top;
  lookalike b();
  virtual bus v;

  initial v = b;
endmodule
