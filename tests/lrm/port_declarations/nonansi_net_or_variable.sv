// A port declared without a net or variable type may be declared again. The second
// declaration says which variable or net the port is, and may give it a value.
module m(q, w, t, p, y, a);
  output [3:0] q, p, y;
  output w, t;
  input [3:0] a;
  logic [3:0] q;
  wand w;
  tri1 t;
  reg [3:0] p = 4'h5;
  wire [3:0] y = ~a;
  initial q = 4'h6;
  assign w = 1'b1;
  assign w = 1'b0;
endmodule

module top;
  logic [3:0] a;
  wire [3:0] q, p, y;
  m u(.q(q), .w(), .t(), .p(p), .y(y), .a(a));
  initial begin
    a = 4'h3;
    #1;
    $display("variable %h", q);
    $display("wand %b", u.w);
    $display("tri1 %b", u.t);
    $display("variable initializer %h", p);
    $display("net assignment %h", y);
    a = 4'hc;
    #1;
    $display("net assignment %h", y);
  end
endmodule
