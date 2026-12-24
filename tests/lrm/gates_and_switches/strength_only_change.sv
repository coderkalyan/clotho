// 28.7, 28.8, 28.13, 28.14: a switch passes on a change of strength even if the value stays.
module top;
  logic en;
  wire a, o, r, f;
  pullup u1 (a);
  bufif1 g1 (a, 1'b1, en);
  nmos  s1 (o, a, 1'b1);
  rnmos s2 (r, a, 1'b1);
  tran  s3 (a, f);
  initial begin
    en = 1'b1;
    #1 $display("en=1 : a=%v nmos=%v rnmos=%v tran=%v", a, o, r, f);
    en = 1'b0;
    #1 $display("en=0 : a=%v nmos=%v rnmos=%v tran=%v", a, o, r, f);
  end
endmodule
