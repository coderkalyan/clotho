// 23.6, 13.3.2: a formal argument of a static task has a path and keeps its value.
module child;
  initial begin
    #2;
    $display("upward %0d", t.n);
  end
endmodule

module top;
  int seen;
  child c();

  task t(input int n);
    seen = n;
  endtask

  initial begin
    t(10);
    #1;
    $display("from the top %0d", top.t.n);
  end
endmodule
