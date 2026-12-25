interface bus;
  logic x = 0;
endinterface

module top;
  union { int n; virtual bus v; } u;
endmodule
