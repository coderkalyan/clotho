// 28.6, 28.7, 28.9: a transition to H or L takes the smallest delay, as one to x does.
module top;
  logic en = 1'b0;
  wire bh, bl, nh, nl, ch;
  bufif1 #(8, 3, 6) g1 (bh, 1'b1, en);
  bufif1 #(3, 8, 6) g2 (bl, 1'b0, en);
  nmos   #(8, 3, 6) s1 (nh, 1'b1, en);
  nmos   #(3, 8, 6) s2 (nl, 1'b0, en);
  cmos   #(8, 3, 6) s3 (ch, 1'b1, en, 1'b1);
  initial begin
    #20 en = 1'bx;
    #2 $display("+2: bufif1=%v,%v nmos=%v,%v cmos=%v", bh, bl, nh, nl, ch);
    #2 $display("+4: bufif1=%v,%v nmos=%v,%v cmos=%v", bh, bl, nh, nl, ch);
  end
endmodule
