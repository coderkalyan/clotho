// An output port is a variable if it has an explicit data type or var, unless a net
// type is written, and otherwise a net. Unwritten, a net is z and a variable is x.
typedef logic [3:0] nib_t;

module m(output a, output signed [5:0] b, output logic c, output integer d,
         output nib_t e, output var f, output wire logic g);
  initial begin
    #1;
    $display("no type      %b", a);
    $display("signed range %b", b);
    $display("logic        %b", c);
    $display("integer      %h", d);
    $display("typedef      %b", e);
    $display("var          %b", f);
    $display("wire logic   %b", g);
  end
endmodule

module top;
  m u();
endmodule
