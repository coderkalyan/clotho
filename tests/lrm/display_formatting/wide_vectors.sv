// Vectors of more than 64 bits: a digit that spans bit 64, a sign, and x bits
// above it.
module top;
  logic [65:0]        v = 66'h2_8000_0000_0000_0007;
  logic signed [95:0] n = -96'sd1180591620717411303424;
  logic [99:0]        u;
  initial begin
    u = '0;
    u[67:64] = 4'bxxxx;
    $display("hex %h", v);
    $display("octal %o", v);
    $display("signed %0d", n);
    $display("x hex %h", u);
    $display("x minimum %0h", u);
    $display("x decimal %0d", u);
  end
endmodule
