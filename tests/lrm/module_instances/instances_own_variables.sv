// 23.3.2: each instance is its own copy of the module, and so is everything
// instantiated below it.
module leaf;
  int n = 1;
endmodule

module mid;
  leaf c();
endmodule

module top;
  mid p(), q();
  initial begin
    #1 p.c.n = 5;
    #1 $display("p.c.n=%0d q.c.n=%0d", p.c.n, q.c.n);
  end
endmodule
