interface probe;
  wire y;
  assign y = top.x;
endinterface

module top;
  logic x = 1;
  probe p();
  virtual probe v;
endmodule
