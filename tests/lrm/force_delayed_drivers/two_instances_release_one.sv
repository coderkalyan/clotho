// Two instances with different sources are forced to different values by
// hierarchical name. Releasing one leaves the other forced, and each returns to
// the value its own assignment delivered.
module dly(input logic [7:0] a);
  logic [7:0] v;
  assign #5 v = a;
endmodule

module top;
  logic [7:0] a, b;
  dly u1(a);
  dly u2(b);
  initial begin
    a = 8'h11;
    b = 8'h22;
    #10 force u1.v = 8'hf1;
    force u2.v = 8'hf2;
    #10 $display("both forced u1=%h u2=%h", u1.v, u2.v);
    release u1.v;
    #10 $display("one released u1=%h u2=%h", u1.v, u2.v);
    release u2.v;
    #10 $display("both released u1=%h u2=%h", u1.v, u2.v);
    $finish;
  end
endmodule
