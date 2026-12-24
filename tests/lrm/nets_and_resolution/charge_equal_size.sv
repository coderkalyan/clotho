// 6.6.4.1, Figure 6-2: two triregs of the same size that hold opposite values both become x
// when connected.
module top;
  logic a, b, d;
  trireg (medium) me1, me2;
  nmos n1 (me1, d, a);
  tranif1 t1 (me1, me2, b);
  initial begin
    a = 1'b1;
    b = 1'b1;
    d = 1'b1;
    #5 $display("%b %b", me1, me2);
    #5 b = 1'b0;
    #5 d = 1'b0;
    #5 a = 1'b0;
    #5 $display("%b %b", me1, me2);
    #5 b = 1'b1;
    #5 $display("%b %b", me1, me2);
  end
endmodule
