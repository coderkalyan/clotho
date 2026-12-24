interface bus;
  logic x = 0;
endinterface

module top;
  union tagged { int n; virtual bus v; } u;
endmodule
