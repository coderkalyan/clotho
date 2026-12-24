// 13.3.2, 6.21: an initialized static local of a task is initialized once in each
// instance of the module, before any call.
module sub;
  task bump;
    static int calls = 100;
    calls++;
    $display("%m %0d", calls);
  endtask
endmodule

module top;
  sub a();
  sub b();

  initial begin
    a.bump();
    a.bump();
    b.bump();
  end
endmodule
