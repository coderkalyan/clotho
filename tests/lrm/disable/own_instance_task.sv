// A name that starts with the module's own name means the instance the disable is in:
// u2 disables its own t, not that of u1. u1 disables t only at 50, when it is not
// executing (9.6.2, example 3; 23.8).
module sub #(parameter int ID = 0, parameter int STOP = 0);
  task t;
    #10 $display("u%0d t finished", ID);
  endtask

  initial begin
    t();
    $display("u%0d after t at %0d", ID, $time);
  end

  initial
    #STOP disable sub.t;
endmodule

module top;
  sub #(1, 50) u1();
  sub #(2, 5) u2();
endmodule
