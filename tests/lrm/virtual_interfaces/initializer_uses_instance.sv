// An initializer can write and read an instance through a handle before the simulation starts
// (6.8, 25.9). The instance's own variable has no initializer that could run later.
interface bus;
  int n;
endinterface

function automatic int set();
  virtual bus h = top.b;
  h.n = 9;
  return h.n;
endfunction

int x = set();

module top;
  bus b();
  initial $display("%0d %0d", x, b.n);
endmodule
