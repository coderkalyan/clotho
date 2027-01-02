// 10.6.1, 10.6.2, 23.3.3.2: a procedural assign in a task to a ref port is one of the
// connected variable, and a release of a force reestablishes it.
module forcer(ref int r);
  initial begin
    #1 force r = 9;
    #1 $display("%0d", r);
    release r;
    #1 $display("%0d", r);
  end
endmodule

module assigner(ref int q);
  task t;
    assign q = 6;
  endtask
  initial t();
endmodule

module top;
  int v;
  assigner a(v);
  forcer f(v);
endmodule
