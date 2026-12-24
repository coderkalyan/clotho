// 23.3.3.7: a simulated net takes the delay of the dominating net alone. The
// interconnect port makes the merge mandatory (23.3.3.7.1), so both ends see the
// wand's 5, or no delay where only the dominated wire has one.
module slow_leaf(p);
  inout p;
  wire #3 p;
endmodule

module fast_leaf(inout wand p);
endmodule

module slow_mid(inout interconnect i);
  slow_leaf l(i);
endmodule

module fast_mid(inout interconnect i);
  fast_leaf l(i);
endmodule

module top;
  logic d = 1'b0;
  wand #5 a;
  wire #5 b;
  assign a = d;
  assign b = d;
  slow_mid s(a);
  fast_mid f(b);

  initial begin
    #10 d = 1'b1;
    #1 $display("after 1: %b %b, %b %b", a, s.l.p, b, f.l.p);
    #3 $display("after 4: %b %b, %b %b", a, s.l.p, b, f.l.p);
    #2 $display("after 6: %b %b, %b %b", a, s.l.p, b, f.l.p);
  end
endmodule
