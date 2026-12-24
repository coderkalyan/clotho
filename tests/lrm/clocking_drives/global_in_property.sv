// 14.14: $global_clock clocks an assertion over successive ticks, written in the
// assertion itself or in a named property. Each module has one global clock and
// asserts only what it declares. An attempt fails one tick after it starts.
module direct;
  bit c;
  global clocking @(posedge c); endclocking
  initial begin
    #7 c = 1;
    repeat (4) #5 c = !c;
  end
  assert property (@($global_clock) 1'b1 |=> 1'b0)
  else $display("%0d in the assertion", $time);
endmodule

module t;
  bit c;
  global clocking @(posedge c); endclocking
  property p(a, b);
    @($global_clock) a |=> b;
  endproperty
  direct d();
  initial begin
    #3 c = 1;
    repeat (4) #5 c = !c;
  end
  assert property (p(1'b1, 1'b0))
  else $display("%0d in a property", $time);
endmodule
