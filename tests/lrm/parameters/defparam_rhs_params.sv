// 23.10.1: the value of a defparam uses the final parameters of the module that holds it.
module leaf;
  parameter int K = 50;
  parameter int P = 0;
endmodule
module mid;
  parameter int K = 1;
  leaf u();
  defparam u.P = K * 2 + 1;
endmodule
module top;
  mid a();
  mid #(.K(5)) b();
  mid c();
  defparam c.K = 7;
  initial begin
    $display("default %0d", a.u.P);
    $display("instance override %0d", b.u.P);
    $display("defparam %0d", c.u.P);
  end
endmodule
