// A.1.6: a generate region is legal directly in an interface.
interface bus;
  generate
    if (1) begin : g
      int v = 1;
    end
  endgenerate
endinterface

module top;
  bus b();
  initial $display("%0d", b.g.v);
endmodule
