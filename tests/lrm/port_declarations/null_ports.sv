// A port without an expression connects to nothing but keeps its place in the
// list, and its name if it has one. The first port may be one.
module m(, a, , .x(), b);
  input a;
  output b;
  assign b = ~a;
endmodule

module top;
  wire y1, y2;
  wire n = 1'b1;
  m u1(, 1'b1, , , y1);
  m u2(.a(1'b0), .x(n), .b(y2));
  initial begin
    #1;
    $display("ordered %b", y1);
    $display("named %b", y2);
    $display("net on empty port %b", n);
  end
endmodule
