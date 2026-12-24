// A non-ANSI output port with a data type and no kind is a variable. Unwritten, a
// variable is x and a net z.
module m(q, r);
  output logic [1:0] q;
  output [1:0] r;
endmodule

module top;
  m u();
  initial begin
    #1;
    $display("data type %b", u.q);
    $display("range only %b", u.r);
  end
endmodule
