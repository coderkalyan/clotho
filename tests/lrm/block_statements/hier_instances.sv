// Each instance of a module has its own blocks and block variables.
module s;
  parameter int K = 0;
  initial
    fork : f
      int v;
      v = K;
    join
endmodule

module m;
  s #(.K(1)) a();
  s #(.K(2)) b();
  initial begin
    #1 $display("read: %0d %0d", a.f.v, b.f.v);
    a.f.v = 5;
    $display("after write: %0d %0d", a.f.v, b.f.v);
  end
endmodule
