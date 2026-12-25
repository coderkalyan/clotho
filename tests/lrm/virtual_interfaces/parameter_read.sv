// Parameters are components of the interface, with the values of its type.
interface bus #(parameter int W = 8);
  localparam int L = W * 2;
  logic [W-1:0] d;
endinterface

module top;
  bus #(16) b();
  virtual bus #(16) v;

  initial begin
    v = b;
    $display("%0d %0d", v.W, v.L);
  end
endmodule
