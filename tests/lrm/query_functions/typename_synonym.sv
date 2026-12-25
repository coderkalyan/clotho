// 20.6.1, 6.11.2, 6.12: reg denotes the type logic, and realtime the type real.
module top;
  reg      r;
  realtime t;
  initial begin
    $display("reg: %s", $typename(r));
    $display("realtime: %s", $typename(t));
  end
endmodule
