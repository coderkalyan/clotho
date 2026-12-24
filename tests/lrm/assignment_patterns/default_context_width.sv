// 10.9.2: the default value is evaluated in the context of each assignment, so ~x is
// extended to the width of each member before it is inverted.
module top;
  logic [7:0] x = 8'hc8;
  struct { logic [15:0] a; logic [31:0] b; } s;
  initial begin
    s = '{default:~x};
    $display("%h %h", s.a, s.b);
  end
endmodule
