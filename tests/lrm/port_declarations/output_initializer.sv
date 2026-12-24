// A variable output port may have an initial value. It is set before any initial
// procedure runs, does not keep the port from being written, and is not inherited.
module ansi(output logic [3:0] a = 4'h5, output var logic b = 1'b1, c);
  initial #2 a = 4'h6;
endmodule

module nonansi(q);
  output var logic [3:0] q = 4'ha;
endmodule

module top;
  wire [3:0] a, q;
  wire b, c;
  ansi u1(.a(a), .b(b), .c(c));
  nonansi u2(.q(q));
  initial begin
    $display("time 0 %h %h", u1.a, u2.q);
    #1;
    $display("a=%h b=%b c=%b q=%h", a, b, c, q);
    #2;
    $display("a=%h", a);
  end
endmodule
