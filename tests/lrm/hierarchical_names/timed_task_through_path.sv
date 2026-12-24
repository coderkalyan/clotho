// 23.6, 13.3.2: a task called by path keeps its instance and its activation across a delay.
module leaf;
  int base, total;

  task automatic run(input int n);
    int k;
    k = n;
    #k total = total * 10 + k + base;
  endtask
endmodule

module top;
  int total = 100;
  leaf a();
  leaf b();

  initial begin
    b.base = 5;
    fork
      a.run(1);
      a.run(2);
      b.run(1);
    join
    $display("a %0d", a.total);
    $display("b %0d", b.total);
    $display("caller %0d", total);
  end
endmodule
