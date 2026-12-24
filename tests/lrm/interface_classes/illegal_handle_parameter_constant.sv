interface class I #(int P = 3);
endclass

module top;
  I#(5) h;
  localparam int Q = h.P;
endmodule
