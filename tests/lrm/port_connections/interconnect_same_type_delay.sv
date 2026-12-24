// 23.3.3.7, Table 23-1: when the merged nets have the same type, the net outside
// is the one used, so its delay applies and that of the port's own net does not.
// The interconnect port makes the merge mandatory (23.3.3.7.1).
module leaf(p);
  inout p;
  wire #5 p;
endmodule

module mid(inout interconnect i);
  leaf l(i);
endmodule

module top;
  logic d = 1'b0;
  wire #3 n;
  assign n = d;
  mid m(n);

  initial begin
    #10 d = 1'b1;
    #2 $display("after 2: outside %b inside %b", n, m.l.p);
    #2 $display("after 4: outside %b inside %b", n, m.l.p);
  end
endmodule
