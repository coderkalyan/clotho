// 23.6: a complete path can be used from a parallel branch, to read and to write.
module leaf;
  int v;
endmodule

module left;
  leaf u();
  initial begin
    #1 top.r.u.v = 5;
    #2 $display("%0d", u.v);
  end
endmodule

module right;
  leaf u();
  initial #2 top.l.u.v = top.r.u.v + 1;
endmodule

module top;
  left l();
  right r();
endmodule
