module test;
  union { bit [3:0] two; logic [3:0] four; } a;
  union { logic [3:0] four; bit [3:0] two; } b;

  initial begin
    $display("2-state first %b", a.two);
    $display("4-state first %b", b.four);
  end
endmodule
