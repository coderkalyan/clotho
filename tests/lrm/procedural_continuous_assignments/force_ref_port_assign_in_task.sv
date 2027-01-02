// A procedural assign in a task and a force through a ref port (23.3.3.2) hold
// one variable: the force overrides the assign, and a release reestablishes it
// (10.6.2).
module forcer(ref int p);
  initial begin
    #2 force p = 99;
    #2 release p;
  end
endmodule

module top;
  int v;
  forcer f(v);
  task hold;
    assign v = 7;
  endtask
  initial begin
    hold();
    #1 v = 1;
    $display("%0d", v);
    #2 $display("%0d", v);
    #2 $display("%0d", v);
  end
endmodule
