// 23.7 a: b is the interface port, not the instance b of the parent.
interface bus;
  int v;
endinterface

module child(bus b);
  initial begin
    #1;
    $display("%0d", b.v);
  end
endmodule

module top;
  bus a();
  bus b();
  child c(a);

  initial begin
    a.v = 1;
    b.v = 2;
  end
endmodule
