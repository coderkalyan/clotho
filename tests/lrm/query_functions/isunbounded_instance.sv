// 20.6.3: the value that counts is the one of the instance, and no number is
// taken for $.
module sub #(parameter int P = 0);
  bit r = $isunbounded(P);
endmodule

module top;
  sub                      u0();
  sub #($)                 u1();
  sub #(-1)                u2();
  sub #(32'sh7fff_ffff)    u3();
  sub #(32'sh8000_0000)    u4();
  initial begin
    #1;
    $display("default %b", u0.r);
    $display("$ %b", u1.r);
    $display("-1 %b", u2.r);
    $display("largest %b", u3.r);
    $display("smallest %b", u4.r);
  end
endmodule
