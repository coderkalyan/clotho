// 6.12.1, 11.4.3.1: an integral value converts to a real by its own signedness.
module top;
  byte             b;
  byte unsigned    ub;
  int              i;
  longint unsigned ul;
  real             r;
  initial begin
    b = 8'hfd;
    r = b;
    $display("byte %.1f", r);
    ub = 8'hfd;
    r = ub;
    $display("byte unsigned %.1f", r);
    i = 32'h8000_0000;
    r = i;
    $display("int %.1f", r);
    ul = 64'h8000_0000_0000_0000;
    r = ul;
    $display("longint unsigned %.1f", r);
  end
endmodule
