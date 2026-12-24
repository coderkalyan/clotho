// 23.10, 6.20.2: a defparam value is converted to the declared type of its target.
module m;
  parameter int Q = 1;
  parameter string S = "ab";
  parameter real R = 1;
  task show();
    real r;
    r = Q;
    $display("int %f", r);
    $display("string %0d %s", S.len(), S);
    $display("real %f", R / 2);
  endtask
endmodule
module top;
  localparam string HELLO = "hello";
  m u();
  defparam u.Q = 6.5;
  defparam u.S = HELLO;
  defparam u.R = 2.5;
  initial u.show();
endmodule
