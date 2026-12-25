// W has no declared type, so it takes the type of its final value (6.20.2).
interface bus #(parameter W = 4);
  int x = 0;
endinterface

module top;
  bus #(8) b();
  virtual bus #(8'd8) v;

  initial v = b;
endmodule
