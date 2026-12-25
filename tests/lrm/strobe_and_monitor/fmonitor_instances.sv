// Each execution of a $fmonitor statement sets up a monitor: in two instances, and twice in one place.
module child #(parameter int ID = 1);
  int v;

  initial begin
    #(ID) $fmonitor(1, "%0d: u%0d v=%0d", $time, ID, v);
    v = 1;
    #10 v = 2;
  end
endmodule

module top;
  int a;

  child #(.ID(1)) u1 ();
  child #(.ID(2)) u2 ();

  initial begin
    #20 repeat (2) $fmonitor(1, "%0d: repeated a=%0d", $time, a);
    #10 a = 1;
    #10 $finish;
  end
endmodule
