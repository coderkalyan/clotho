// Several output ports can show the same variable, whole or in part, or the same net,
// even as one name listed twice. At time 2 only bits outside port s change.
module variable_out(q, .r(q), .s(q[2:1]));
  output [3:0] q;
  logic [3:0] q;
  initial begin
    q = 4'b0100;
    #2;
    q = 4'b1101;
    #2;
    q = 4'b1011;
  end
endmodule

module net_out(o, o, d);
  output o;
  input d;
  assign o = ~d;
endmodule

module top;
  logic d;
  wire [3:0] a, b;
  wire [1:0] c;
  wire o1, o2;
  variable_out u1(.q(a), .r(b), .s(c));
  net_out u2(o1, o2, d);
  initial begin
    d = 1'b0;
    #1;
    $display("variable q=%b r=%b s=%b", a, b, c);
    $display("net %b %b", o1, o2);
    d = 1'b1;
    #2;
    $display("variable q=%b r=%b s=%b", a, b, c);
    $display("net %b %b", o1, o2);
    #2;
    $display("variable q=%b r=%b s=%b", a, b, c);
  end
endmodule
