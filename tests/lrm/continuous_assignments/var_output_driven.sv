// A variable may be driven by one module output or one primitive output.
module inv(input logic i, output logic o);
  assign o = ~i;
endmodule

module top;
  logic a, m, p;
  inv u(.i(a), .o(m));
  not g(p, a);
  initial begin
    a = 0;
    #1 $display("m=%b p=%b", m, p);
    a = 1;
    #1 $display("m=%b p=%b", m, p);
  end
endmodule
