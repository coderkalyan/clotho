// The net or variable of a non-ANSI port may be declared before its port declaration.
module m(q, w);
  logic q;
  output q;
  wand w;
  output w;
  initial q = 1'b1;
  assign w = 1'b1;
  assign w = 1'b0;
endmodule

module top;
  wire q, w;
  m u(.q(q), .w());
  initial begin
    #1;
    $display("variable %b", q);
    $display("net %b", u.w);
  end
endmodule
