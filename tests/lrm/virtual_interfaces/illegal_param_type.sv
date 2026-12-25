interface bus #(parameter type T = int);
  T d;
endinterface

module top;
  bus #(logic [7:0]) b();
  virtual bus #(bit [7:0]) v;

  initial v = b;
endmodule
