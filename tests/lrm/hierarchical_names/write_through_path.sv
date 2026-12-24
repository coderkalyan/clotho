// 23.6: a path can be written by an assignment and by a subroutine's output.
module leaf;
  int a, b, c;
  initial begin
    #5;
    $display("blocking %0d", a);
    $display("nonblocking %0d", b);
    $display("output argument %0d", c);
  end
endmodule

module top;
  leaf u();

  task get(output int x);
    x = 3;
  endtask

  initial begin
    u.a = 1;
    u.b <= 2;
    get(u.c);
  end
endmodule
