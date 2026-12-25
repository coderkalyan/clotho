interface bus;
  int x = 0;
  modport mon (input x);
endinterface

module top;
  virtual bus v;

  function automatic void f(ref virtual bus.mon m);
  endfunction

  initial f(v);
endmodule
