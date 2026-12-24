// Each specialization of a class has a handle to its own type of interface.
interface bus #(parameter int W = 8);
  logic [W-1:0] d = '0;
endinterface

class driver #(parameter int W = 8);
  virtual bus #(W) v;

  function new(virtual bus #(W) h);
    v = h;
  endfunction

  function void ones();
    v.d = '1;
  endfunction
endclass

module top;
  bus #(16) b16();
  bus #(4) b4();

  initial begin
    driver #(16) d16;
    driver #(4) d4;
    d16 = new(b16);
    d4 = new(b4);
    d16.ones();
    d4.ones();
    $display("%b %b", b16.d, b4.d);
  end
endmodule
