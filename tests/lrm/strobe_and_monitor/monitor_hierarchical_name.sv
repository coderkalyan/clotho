// %m in a $monitor names the scope that called it, also when another module makes the change.
module child;
  int a, b;

  task watch;
    $monitor("%m b=%0d", b);
  endtask

  initial begin
    $monitor("%m a=%0d", a);
    #20 watch;
    b = 1;
  end
endmodule

module top;
  child u ();

  initial begin
    #10 u.a = 1;
    #20 u.b = 2;
    #10 $finish;
  end
endmodule
