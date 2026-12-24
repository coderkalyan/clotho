// 14.14: a property is declared in a module with one global clock and asserted in
// a module with another. $global_clock is that of the module asserting it. An
// attempt fails one tick after it starts.
module other;
  bit c;
  global clocking @(posedge c); endclocking
  property p(a, b);
    @($global_clock) a |=> b;
  endproperty
  initial begin
    #7 c = 1;
    repeat (4) #5 c = !c;
  end
endmodule

module t;
  bit c;
  global clocking @(posedge c); endclocking
  initial begin
    #3 c = 1;
    repeat (4) #5 c = !c;
  end
  assert property (other.p(1'b1, 1'b0))
  else $display("%0d", $time);
endmodule
