module test;
  union packed { bit [3:0] two; logic [3:0] four; } mixed;
  union packed { bit [3:0] a; bit [3:0] b; } two_state;

  initial begin
    $display("mixed %b", mixed);
    $display("two_state %b", two_state);
  end
endmodule
