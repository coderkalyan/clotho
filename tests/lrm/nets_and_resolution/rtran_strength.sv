// 28.14, Table 28-8: each rtran on the way reduces the strength once more, down to small,
// which stays small. The driven end keeps its own strength.
module top;
  wire a = 1'b1;
  wire b, c;
  rtran t1 (a, b);
  rtran t2 (b, c);
  wire (supply1, supply0) s0 = 1'b0;
  wire s1, s2, s3, s4, s5;
  rtran r1 (s0, s1);
  rtran r2 (s1, s2);
  rtran r3 (s2, s3);
  rtran r4 (s3, s4);
  rtran r5 (s4, s5);
  initial begin
    #1;
    $display("from strong 1: %v %v %v", a, b, c);
    $display("from supply 0: %v %v %v %v %v %v", s0, s1, s2, s3, s4, s5);
  end
endmodule
