// Each module instance has its own static task: disabling the task of u1 ends the
// process that u1's activation forked, and leaves that of u2 alone (9.6.2, 13.3.2,
// 23.6).
module sub #(parameter int ID = 0);
  task t;
    fork
      #10 $display("u%0d child at %0d", ID, $time);
    join
    $display("u%0d join done at %0d", ID, $time);
  endtask

  initial
    t();
endmodule

module top;
  sub #(1) u1();
  sub #(2) u2();

  initial
    #5 disable u1.t;
endmodule
