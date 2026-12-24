interface class I #(int P = 3);
  parameter int Q = P * 2;
endclass

class C implements I#(5);
endclass

module top;
  localparam int FIVE = I#(5)::P;
  bit [I#(5)::Q-1:0] v;
  C c;
  I#(5) h;
  initial begin
    c = new;
    h = c;
    $display("default: %0d %0d", I#()::P, I#()::Q);
    $display("constant: %0d %0d", FIVE, $bits(v));
    $display("handle: %0d %0d", h.P, h.Q);
  end
endmodule
