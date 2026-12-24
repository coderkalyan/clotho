// 11.3.6, 11.8.2: the unsigned outer expression zero-extends the value of the inner assignment,
// and does not stop the inner assignment from sign-extending its own right-hand side.
module top;
  logic [31:0] u;
  shortint s;
  byte b;
  initial begin
    b = -1;
    u = 32'd0 + (s = b);
    $display("u=%h s=%h", u, s);
  end
endmodule
