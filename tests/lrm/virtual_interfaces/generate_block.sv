// A variable in a generate block of the interface is reached through a handle.
interface bus;
  for (genvar i = 0; i < 2; i++) begin : g
    logic [7:0] e = 0;
  end
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = b;
    v.g[1].e = 8'h22;
    $display("%h %h %h", v.g[0].e, v.g[1].e, a.g[1].e);
  end
endmodule
