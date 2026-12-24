// A label before begin or fork is the name of the block, also at its end.
module m;
  initial begin : b
    l1: begin
      int v;
      v = 1;
    end : l1
    l2: fork
      int v;
      v = 2;
    join : l2
    l3: fork
      int v;
      v = 3;
    join_any : l3
    l4: fork
      int v;
      v = 4;
    join_none : l4
    #1 $display("%0d %0d %0d %0d", l1.v, m.b.l2.v, l3.v, m.b.l4.v);
  end
endmodule
