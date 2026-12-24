// One display list is active in the whole simulation, not one in each instance.
module child #(parameter int ID = 1);
  int v;

  initial begin
    #(ID) $monitor("%0d: u%0d v=%0d", $time, ID, v);
    v = 1;
    #10 v = 2;
  end
endmodule

module top;
  child #(.ID(1)) u1 ();
  child #(.ID(2)) u2 ();

  initial #30 $finish;
endmodule
