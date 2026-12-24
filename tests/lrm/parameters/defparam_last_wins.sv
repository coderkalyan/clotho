// 23.10.1: of several defparams for one parameter, the last in the source text gives the value.
module leaf;
  parameter int P = 0;
endmodule
module before_top;
  leaf u();
  defparam u.P = 5;
endmodule
module top;
  leaf s();
  before_top b();
  after_top a();
  defparam s.P = 1;
  defparam s.P = 2;
  defparam b.u.P = 9;
  defparam a.u.P = 9;
  initial begin
    $display("same module %0d", s.P);
    $display("outer module last %0d", b.u.P);
    $display("inner module last %0d", a.u.P);
  end
endmodule
module after_top;
  leaf u();
  defparam u.P = 5;
endmodule
