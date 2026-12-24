// 11.4.1, 11.4.2: each operator applies its own operation to the target.
module top;
  logic [7:0] a;
  logic signed [7:0] s;
  initial begin
    a = 29; a += 7;  $display("+= %0d", a);
    a = 29; a -= 7;  $display("-= %0d", a);
    a = 29; a *= 7;  $display("*= %0d", a);
    a = 29; a /= 7;  $display("/= %0d", a);
    a = 29; a %= 7;  $display("%%= %0d", a);
    a = 29; a &= 7;  $display("&= %0d", a);
    a = 29; a |= 7;  $display("|= %0d", a);
    a = 29; a ^= 7;  $display("^= %0d", a);
    s = 8'h96; s <<= 1;  $display("<<= %h", s);
    s = 8'h96; s >>= 1;  $display(">>= %h", s);
    s = 8'h96; s <<<= 1; $display("<<<= %h", s);
    s = 8'h96; s >>>= 1; $display(">>>= %h", s);
    a = 29; a++; $display("a++ %0d", a);
    a = 29; ++a; $display("++a %0d", a);
    a = 29; a--; $display("a-- %0d", a);
    a = 29; --a; $display("--a %0d", a);
  end
endmodule
