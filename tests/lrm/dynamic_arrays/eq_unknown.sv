// 11.4.5: == and != give x when an unknown element leaves the relation ambiguous, but a
// definite difference in another element settles it.
module test;
  logic [3:0] a[];
  logic [3:0] b[];
  initial begin
    a = new[2];
    b = new[2];
    a[0] = 4'bxxxx;
    a[1] = 4'd1;
    b[0] = 4'd0;
    b[1] = 4'd1;
    $display("%b %b", a == b, a != b);
    b[1] = 4'd2;
    $display("%b %b", a == b, a != b);
  end
endmodule
