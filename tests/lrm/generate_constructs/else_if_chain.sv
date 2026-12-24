// 27.5: an else-if chain is directly nested: one name for every branch and no extra level.
module m #(parameter P = 0);
  if (P == 0) begin : u
    int v = 10;
  end
  else if (P == 1) begin : u
    int v = 11;
  end
  else if (P == 2) begin : u
    int v = 12;
  end
  else begin : u
    int v = 13;
  end
endmodule

module top;
  m #(0) a();
  m #(1) b();
  m #(2) c();
  m #(3) d();
  initial $display("%0d %0d %0d %0d", a.u.v, b.u.v, c.u.v, d.u.v);
endmodule
