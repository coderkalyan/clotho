// 23.6, 23.8: two instances of a module call the task and the function of one other
// instance, whose variables they share.
module monitor_unit;
  int calls, sum;

  task automatic note(input int who, input int v);
    calls++;
    sum += who * 100 + v;
    #1;
  endtask

  function int total();
    return sum;
  endfunction
endmodule

module driver(input var int id, input var int v);
  initial begin
    #1;
    #(id * 10);
    top.m.note(id, v);
    top.m.note(id, v + 1);
    $display("%0d sees %0d", id, top.m.total());
  end
endmodule

module top;
  monitor_unit m();
  driver d0(.id(1), .v(10));
  driver d1(.id(2), .v(20));

  initial #50 $display("calls %0d, sum %0d", m.calls, m.sum);
endmodule
